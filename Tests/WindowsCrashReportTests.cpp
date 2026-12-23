// WindowsCrashReportTests: the crash reporter names a function from Tests.pdb. A build-flag change that drops the
// names would otherwise show only the next time a Windows test crashes.
#include "WindowsCrashReport.h"

#if defined(_WIN32)

#include <string>

TEST(WindowsCrashReport, NamesAFunctionFromTheSymbolFile) {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring pdb(exe);
    pdb.replace(pdb.rfind(L'.'), std::wstring::npos, L".pdb");
    if (GetFileAttributesW(pdb.c_str()) == INVALID_FILE_ATTRIBUTES)
        GTEST_SKIP() << "built without AGENTSYNTH_TEST_PDB";

    const auto address = reinterpret_cast<DWORD64>(&::testing::UnitTest::GetInstance);
    const auto text = synth::tests::crashreport::describeAddress(GetCurrentProcess(), address);
    EXPECT_NE(text.find("UnitTest::GetInstance"), std::string::npos) << text;
}

#endif
