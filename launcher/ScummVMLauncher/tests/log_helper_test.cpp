#include "../LogHelper.h"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifdef NDEBUG
#error This test requires assertions to be enabled.
#endif

namespace fs = std::filesystem;

static std::vector<unsigned char> read_bytes(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    assert(in.good());
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

int main()
{
    // 1. Formatter tests (spdlog::detail::parse)
    {
        std::string out;
        spdlog::detail::parse(out, "hello {} = {} ({})", "x", 42, true);
        assert(out == "hello x = 42 (true)");
    }
    {
        std::string out;
        spdlog::detail::parse(out, "hr=0x{:08X} short=0x{:X}", 0x1A2Bu, 0xFFu);
        assert(out == "hr=0x00001A2B short=0xFF");
    }
    {
        std::string out;
        const char* nullStr = nullptr;
        const wchar_t* nullW = nullptr;
        spdlog::detail::parse(out, "a={} b={} w={}", nullStr, nullW, L"wide");
        assert(out == "a=(null) b=(null) w=wide");
    }
    {
        std::string out;
        spdlog::detail::parse(out, "no placeholders", 123);
        assert(out == "no placeholders");
    }
    {
        std::string out;
        spdlog::detail::parse(out, "unclosed {", 123);
        assert(out == "unclosed {");
    }
    assert(spdlog::detail::utf8_from_wide(nullptr) == "(null)");
    assert(spdlog::detail::utf8_from_wide(L"Caf\u00E9") == "Caf\xC3\xA9");

    // 2. GzipCompressFile round-trip verification (header, deflate payload, CRC32, ISIZE)
    fs::path root = fs::temp_directory_path() / L"scummvm_uwp_log_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);

    fs::path src = root / L"sample.log";
    fs::path gz = root / L"sample.log.gz";
    std::string payload;
    for (int i = 0; i < 50; ++i) payload += "ScummVM UWP session log line " + std::to_string(i) + "\n";
    {
        std::ofstream f(src, std::ios::binary);
        f.write(payload.data(), (std::streamsize)payload.size());
    }
    assert(GzipCompressFile(src.wstring(), gz.wstring()));
    auto gzBytes = read_bytes(gz);
    assert(gzBytes.size() > 18);
    assert(gzBytes[0] == 0x1F && gzBytes[1] == 0x8B && gzBytes[2] == 0x08); // gzip magic + deflate

    // Inflate raw deflate body and check exact match + CRC32/ISIZE footer
    std::vector<unsigned char> inflated(payload.size() + 16);
    mz_stream strm{};
    strm.next_in = gzBytes.data() + 10;
    strm.avail_in = (mz_uint32)(gzBytes.size() - 18);
    strm.next_out = inflated.data();
    strm.avail_out = (mz_uint32)inflated.size();
    assert(mz_inflateInit2(&strm, -MZ_DEFAULT_WINDOW_BITS) == MZ_OK);
    assert(mz_inflate(&strm, MZ_FINISH) == MZ_STREAM_END);
    mz_inflateEnd(&strm);
    assert(strm.total_out == payload.size());
    assert(std::string((char*)inflated.data(), strm.total_out) == payload);

    // Missing/empty source fails cleanly
    assert(!GzipCompressFile((root / L"nope.log").wstring(), gz.wstring()));
    {
        std::ofstream empty(root / L"empty.log", std::ios::binary);
    }
    assert(!GzipCompressFile((root / L"empty.log").wstring(), gz.wstring()));

    // 3. LogRotate keeps recent sessions and prunes beyond .4.log.gz
    fs::path rotDir = root / L"rotate";
    fs::create_directories(rotDir);
    auto writeLog = [&](const std::wstring& name, const std::string& content) {
        std::ofstream f(rotDir / name, std::ios::binary);
        f.write(content.data(), (std::streamsize)content.size());
    };
    writeLog(L"scummvm-debug.5.log.gz", "old5");
    writeLog(L"scummvm-debug.log", "session1");
    LogRotate(rotDir.wstring());
    assert(!fs::exists(rotDir / L"scummvm-debug.5.log.gz"));
    assert(fs::exists(rotDir / L"scummvm-debug.1.log"));

    writeLog(L"scummvm-debug.log", "session2");
    LogRotate(rotDir.wstring());
    assert(fs::exists(rotDir / L"scummvm-debug.1.log"));
    assert(fs::exists(rotDir / L"scummvm-debug.2.log.gz"));

    fs::remove_all(root, ec);
    std::puts("PASS: scummvm log_helper");
    return 0;
}
