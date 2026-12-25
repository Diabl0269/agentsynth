// The agent server's HTTP framing and access gate: what is read, what is refused before the app sees it.

#include "AI/Mcp/McpHttp.h"
#include <gtest/gtest.h>

using namespace synth::mcp;

namespace {

constexpr const char* kToken = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

std::string post(const std::string& body, const std::string& extraHeaders = {},
                 const std::string& auth = std::string("Authorization: Bearer ") + kToken + "\r\n") {
    return "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:5000\r\nContent-Type: application/json\r\n" + auth + extraHeaders +
           "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

HttpRequest parsed(const std::string& raw) {
    const auto parse = parseHttpRequest(raw);
    EXPECT_EQ(parse.state, HttpParse::State::complete);
    return parse.request;
}

int gateStatus(const std::string& raw) {
    const auto refusal = gateRequest(parsed(raw), kToken);
    return refusal.has_value() ? refusal->status : 0;
}

} // namespace

TEST(McpHttp, ReadsAWholeRequestOnlyOnceTheBodyHasArrived) {
    const auto raw = post(R"({"jsonrpc":"2.0"})");
    EXPECT_EQ(parseHttpRequest(raw.substr(0, raw.size() - 3)).state, HttpParse::State::incomplete);
    EXPECT_EQ(parseHttpRequest(raw.substr(0, 20)).state, HttpParse::State::incomplete);
    const auto request = parsed(raw);
    EXPECT_EQ(request.method, "POST");
    EXPECT_EQ(request.path, "/mcp");
    EXPECT_EQ(request.body, R"({"jsonrpc":"2.0"})");
    EXPECT_EQ(request.headers["content-type"], "application/json"); // keys are lower-cased
}

TEST(McpHttp, AGoodRequestPassesTheGate) { EXPECT_EQ(gateStatus(post("{}")), 0); }

TEST(McpHttp, ARightKeyIsRefusedOnceItsLifetimeEnds) {
    const auto request = parsed(post("{}"));
    EXPECT_FALSE(gateRequest(request, kToken, 0, 5000).has_value());    // never expires
    EXPECT_FALSE(gateRequest(request, kToken, 6000, 5000).has_value()); // not yet
    const auto refusal = gateRequest(request, kToken, 5000, 5000);      // exactly then
    ASSERT_TRUE(refusal.has_value());
    EXPECT_EQ(refusal->status, 401);
    // A wrong key still reads as a wrong key, so an expired key's answer never confirms a guess.
    const auto wrong = parsed(post("{}", {}, "Authorization: Bearer nope\r\n"));
    ASSERT_TRUE(gateRequest(wrong, kToken, 5000, 9000).has_value());
    EXPECT_NE(gateRequest(wrong, kToken, 5000, 9000)->body.find("wrong token"), std::string::npos);
}

TEST(McpHttp, ARequestFromAWebPageIsRefusedEvenWithTheRightToken) {
    EXPECT_EQ(gateStatus(post("{}", "Origin: https://example.com\r\n")), 403);
    EXPECT_EQ(gateStatus(post("{}", "Origin: null\r\n")), 403);
    EXPECT_EQ(gateStatus(post("{}", "Origin: http://127.0.0.1:5000\r\n")), 403);
}

TEST(McpHttp, AMissingOrWrongTokenIsRefused) {
    EXPECT_EQ(gateStatus(post("{}", {}, "")), 401);
    EXPECT_EQ(gateStatus(post("{}", {}, "Authorization: Bearer nope\r\n")), 401);
    EXPECT_EQ(gateStatus(post("{}", {}, std::string("Authorization: Basic ") + kToken + "\r\n")), 401);
    std::string almost = kToken;
    almost.back() = '0';
    EXPECT_EQ(gateStatus(post("{}", {}, "Authorization: Bearer " + almost + "\r\n")), 401);
}

TEST(McpHttp, AnotherHostNameIsRefused) {
    auto raw = post("{}");
    raw.replace(raw.find("127.0.0.1:5000"), 14, "evil.example:5000");
    EXPECT_EQ(gateStatus(raw), 403);
    auto local = post("{}");
    local.replace(local.find("127.0.0.1:5000"), 14, "localhost:5000");
    EXPECT_EQ(gateStatus(local), 0);
}

TEST(McpHttp, OnlyPostToTheMcpPathIsAnswered) {
    EXPECT_EQ(gateStatus("GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"), 405);
    const auto refusal = gateRequest(parsed("GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"), kToken);
    ASSERT_TRUE(refusal.has_value());
    EXPECT_EQ(refusal->extraHeaders["Allow"], "POST");
    auto other = post("{}");
    other.replace(other.find("/mcp"), 4, "/x");
    EXPECT_EQ(gateStatus(other), 404);
}

TEST(McpHttp, BodiesWithoutALengthOrTooBigAreRefusedBeforeTheyAreRead) {
    const auto chunked = parseHttpRequest("POST /mcp HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n");
    EXPECT_EQ(chunked.state, HttpParse::State::refused);
    EXPECT_EQ(chunked.refusal.status, 411);
    EXPECT_EQ(parseHttpRequest("POST /mcp HTTP/1.1\r\nHost: x\r\n\r\n").refusal.status, 411);
    const auto big =
        parseHttpRequest("POST /mcp HTTP/1.1\r\nContent-Length: " + std::to_string(kMaxBodyBytes + 1) + "\r\n\r\n");
    EXPECT_EQ(big.refusal.status, 413);
    EXPECT_EQ(parseHttpRequest("POST /mcp HTTP/1.1\r\nContent-Length: -1\r\n\r\n").refusal.status, 400);
    EXPECT_EQ(parseHttpRequest(std::string(kMaxHeaderBytes + 10, 'a')).refusal.status, 400);
    EXPECT_EQ(parseHttpRequest("nonsense\r\n\r\n").refusal.status, 400);
}

TEST(McpHttp, ResponsesCloseTheConnectionAndCarryTheirLength) {
    const auto wire = formatHttpResponse(jsonResponse(200, R"({"a":1})"));
    EXPECT_EQ(wire.rfind("HTTP/1.1 200 OK\r\n", 0), 0u);
    EXPECT_NE(wire.find("Content-Type: application/json\r\n"), std::string::npos);
    EXPECT_NE(wire.find("Content-Length: 7\r\n"), std::string::npos);
    EXPECT_NE(wire.find("Connection: close\r\n"), std::string::npos);
    EXPECT_EQ(wire.substr(wire.size() - 7), R"({"a":1})");
    const auto accepted = formatHttpResponse(jsonResponse(200, {}));
    EXPECT_EQ(accepted.rfind("HTTP/1.1 202 Accepted\r\n", 0), 0u);
}

TEST(McpHttp, ConstantTimeEqualsComparesWholeStrings) {
    EXPECT_TRUE(constantTimeEquals("abc", "abc"));
    EXPECT_FALSE(constantTimeEquals("abc", "abd"));
    EXPECT_FALSE(constantTimeEquals("abc", "abcd"));
    EXPECT_FALSE(constantTimeEquals("", "a"));
}
