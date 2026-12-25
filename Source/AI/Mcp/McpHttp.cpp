// Concern: the agent server's HTTP layer -- framing one request, refusing what may not reach the server, and writing
// the response. No sockets and no JSON-RPC here.

#include "AI/Mcp/McpHttp.h"

namespace synth::mcp {

namespace {

HttpResponse refusalOf(int status, const juce::String& message) {
    auto* object = new juce::DynamicObject();
    juce::var error(object);
    object->setProperty("error", message);
    return jsonResponse(status, juce::JSON::toString(error, /*allOnOneLine=*/true));
}

HttpParse refused(int status, const juce::String& message) {
    HttpParse parse;
    parse.state = HttpParse::State::refused;
    parse.refusal = refusalOf(status, message);
    return parse;
}

juce::String reasonPhrase(int status) {
    switch (status) {
    case 200:
        return "OK";
    case 202:
        return "Accepted";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 411:
        return "Length Required";
    case 413:
        return "Payload Too Large";
    default:
        return "Error";
    }
}

// The Host a loopback client sends: the address it dialled, with or without the port. Anything else is a page that
// resolved its own name to 127.0.0.1 (DNS rebinding), which the token alone would also stop; both are checked.
bool isLoopbackHost(const juce::String& hostHeader) {
    auto host = hostHeader.trim().toLowerCase();
    if (host.startsWithChar('[')) // [::1]:port
        host = host.upToFirstOccurrenceOf("]", true, false);
    else if (host.containsChar(':'))
        host = host.upToFirstOccurrenceOf(":", false, false);
    return host == "127.0.0.1" || host == "localhost" || host == "[::1]";
}

} // namespace

// Only the headers are scanned until the blank line arrives; the body is then taken by Content-Length alone, so a
// client can never make the server wait on a chunked or unbounded stream.
HttpParse parseHttpRequest(const std::string& buffer) {
    const auto headerEnd = buffer.find("\r\n\r\n");
    if (headerEnd == std::string::npos)
        return buffer.size() > kMaxHeaderBytes ? refused(400, "request headers too large") : HttpParse{};
    if (headerEnd > kMaxHeaderBytes)
        return refused(400, "request headers too large");

    const auto head = juce::String::fromUTF8(buffer.data(), static_cast<int>(headerEnd));
    auto lines = juce::StringArray::fromLines(head);
    if (lines.isEmpty())
        return refused(400, "empty request");
    const auto requestLine = juce::StringArray::fromTokens(lines[0], " ", {});
    if (requestLine.size() != 3 || !requestLine[2].startsWith("HTTP/1."))
        return refused(400, "malformed request line");

    HttpParse parse;
    parse.request.method = requestLine[0];
    parse.request.path = requestLine[1].upToFirstOccurrenceOf("?", false, false);
    for (int i = 1; i < lines.size(); ++i) {
        const auto& line = lines[i];
        if (line.isEmpty())
            continue;
        if (!line.containsChar(':'))
            return refused(400, "malformed header");
        const auto key = line.upToFirstOccurrenceOf(":", false, false).trim().toLowerCase();
        const auto value = line.fromFirstOccurrenceOf(":", false, false).trim();
        if (parse.request.headers.containsKey(key))
            parse.request.headers.set(key, parse.request.headers[key] + ", " + value);
        else
            parse.request.headers.set(key, value);
    }

    if (parse.request.headers.containsKey("transfer-encoding"))
        return refused(411, "send the body with a Content-Length");
    size_t length = 0;
    if (parse.request.headers.containsKey("content-length")) {
        const auto text = parse.request.headers["content-length"];
        if (text.isEmpty() || !text.containsOnly("0123456789") || text.length() > 9)
            return refused(400, "bad Content-Length");
        length = static_cast<size_t>(text.getLargeIntValue());
    } else if (parse.request.method == "POST") {
        return refused(411, "send the body with a Content-Length");
    }
    if (length > kMaxBodyBytes)
        return refused(413, "request body too large");

    const auto bodyStart = headerEnd + 4;
    if (buffer.size() < bodyStart + length)
        return HttpParse{};
    parse.request.body = buffer.substr(bodyStart, length);
    parse.state = HttpParse::State::complete;
    return parse;
}

// Order matters: the cheap structural refusals first, then the browser refusal (a page must never learn whether its
// guess at the token was right), then the token. Nothing here reads the body.
std::optional<HttpResponse> gateRequest(const HttpRequest& request, const juce::String& token, juce::int64 expiresAtMs,
                                        juce::int64 nowMs) {
    jassert(token.isNotEmpty());
    if (request.path != kMcpPath)
        return refusalOf(404, "not found");
    if (request.method != "POST") {
        auto response = refusalOf(405, "this server answers POST only");
        response.extraHeaders.set("Allow", "POST");
        return response;
    }
    if (request.headers.containsKey("origin"))
        return refusalOf(403, "requests from a web page are refused");
    if (!isLoopbackHost(request.headers["host"]))
        return refusalOf(403, "unexpected Host");
    const auto authorization = request.headers["authorization"];
    const bool bearer = authorization.startsWithIgnoreCase("Bearer ");
    if (token.isEmpty() || !bearer || !constantTimeEquals(authorization.substring(7).trim(), token))
        return refusalOf(401, "missing or wrong token");
    // After the token, so a wrong key never learns that a right one exists but has run out.
    if (expiresAtMs > 0 && nowMs >= expiresAtMs)
        return refusalOf(401, "key expired: press New key in Settings and copy the setup again");
    return std::nullopt;
}

bool constantTimeEquals(const juce::String& a, const juce::String& b) {
    const auto left = a.toStdString();
    const auto right = b.toStdString();
    unsigned int difference = left.size() == right.size() ? 0u : 1u;
    const auto n = std::max(left.size(), right.size());
    for (size_t i = 0; i < n; ++i) {
        const auto l = i < left.size() ? static_cast<unsigned char>(left[i]) : 0u;
        const auto r = i < right.size() ? static_cast<unsigned char>(right[i]) : 0u;
        difference |= l ^ r;
    }
    return difference == 0;
}

HttpResponse jsonResponse(int status, const juce::String& body) {
    HttpResponse response;
    if (body.isEmpty()) {
        response.status = 202;
        return response;
    }
    response.status = status;
    response.contentType = "application/json";
    response.body = body.toStdString();
    return response;
}

std::string formatHttpResponse(const HttpResponse& response) {
    juce::String head = "HTTP/1.1 " + juce::String(response.status) + " " + reasonPhrase(response.status) + "\r\n";
    if (response.contentType.isNotEmpty())
        head << "Content-Type: " << response.contentType << "\r\n";
    head << "Content-Length: " << juce::String(static_cast<juce::int64>(response.body.size())) << "\r\n";
    for (int i = 0; i < response.extraHeaders.size(); ++i)
        head << response.extraHeaders.getAllKeys()[i] << ": " << response.extraHeaders.getAllValues()[i] << "\r\n";
    head << "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    return head.toStdString() + response.body;
}

} // namespace synth::mcp
