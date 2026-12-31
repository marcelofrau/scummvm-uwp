#include "../BootstrapLogic.h"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>

#ifdef NDEBUG
#error This test requires assertions to be enabled.
#endif

namespace fs = std::filesystem;

static std::string to_utf8(const std::wstring& w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? (size_t)n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

int main()
{
    using namespace scummvm_uwp::bootstrap_detail;

    fs::path root = fs::temp_directory_path() / L"scummvm_uwp_bootstrap_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);

    // Redirect log sink into temp dir so we don't pollute %LOCALAPPDATA%
    spdlog::g_logPath = (root / L"test.log").wstring();

    // Build a real test zip containing nested files and a path-traversal entry
    fs::path zipPath = root / L"scummvm.zip";
    {
        mz_zip_archive zip{};
        assert(mz_zip_writer_init_file(&zip, to_utf8(zipPath.wstring()).c_str(), 0));
        const char* data1 = "theme-bytes";
        const char* data2 = "font-bytes";
        const char* evil = "should-not-escape";
        assert(mz_zip_writer_add_mem(&zip, "themes/modern.zip", data1, strlen(data1), MZ_BEST_SPEED));
        assert(mz_zip_writer_add_mem(&zip, "fonts/default.dat", data2, strlen(data2), MZ_BEST_SPEED));
        assert(mz_zip_writer_add_mem(&zip, "../escaped.txt", evil, strlen(evil), MZ_BEST_SPEED));
        assert(mz_zip_writer_finalize_archive(&zip));
        assert(mz_zip_writer_end(&zip));
    }

    fs::path systemDir = root / L"system";
    assert(!DirectoryHasData(systemDir.wstring()));

    // 1. First run extracts zip, ignores "../escaped.txt", writes default scummvm.ini & .scummvm-ready
    bool extracted = false;
    assert(StageZipIfNeeded(zipPath.wstring(), systemDir.wstring(), L"2026.4.1.1", true, &extracted));
    assert(extracted);
    assert(fs::exists(systemDir / L"themes" / L"modern.zip"));
    assert(fs::exists(systemDir / L"fonts" / L"default.dat"));
    assert(!fs::exists(root / L"escaped.txt")); // traversal entry must be skipped!
    assert(fs::exists(systemDir / L"scummvm.ini"));
    assert(DirectoryHasData(systemDir.wstring()));

    std::string ready;
    assert(ReadUtf8File((systemDir / L".scummvm-ready").wstring(), ready));
    assert(ready == "2026.4.1.1");

    // 2. Customize scummvm.ini; second run with same version skips extraction and preserves user config
    WriteUtf8File((systemDir / L"scummvm.ini").wstring(), "[scummvm]\ncustom=user_value\n");
    extracted = true;
    assert(StageZipIfNeeded(zipPath.wstring(), systemDir.wstring(), L"2026.4.1.1", true, &extracted));
    assert(!extracted);
    std::string ini;
    assert(ReadUtf8File((systemDir / L"scummvm.ini").wstring(), ini));
    assert(ini.find("custom=user_value") != std::string::npos);

    // 3. Version bump re-extracts zip AND preserves user scummvm.ini!
    extracted = false;
    assert(StageZipIfNeeded(zipPath.wstring(), systemDir.wstring(), L"2026.4.1.2", true, &extracted));
    assert(extracted);
    assert(ReadUtf8File((systemDir / L".scummvm-ready").wstring(), ready));
    assert(ready == "2026.4.1.2");
    assert(ReadUtf8File((systemDir / L"scummvm.ini").wstring(), ini));
    assert(ini.find("custom=user_value") != std::string::npos);

    // 4. Missing zip returns false gracefully
    assert(!StageZipIfNeeded((root / L"missing.zip").wstring(), systemDir.wstring(), L"2026.4.1.3", true, &extracted));
    assert(!ExtractZip(to_utf8((root / L"missing.zip").wstring()), (root / L"nowhere").wstring()));

    fs::remove_all(root, ec);
    std::puts("PASS: scummvm bootstrap");
    return 0;
}
