#pragma once
// Pure Win32/STL + miniz bootstrap helpers (no WinRT dependencies).

#include "LogHelper.h"
#include "miniz.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace scummvm_uwp
{
namespace bootstrap_detail
{
inline std::wstring Utf8ToWide(const std::string& s)
{
    if (s.empty())
        return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0)
        return {};
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

inline bool CreateParentsForFile(const std::wstring& filePath)
{
    std::filesystem::path p(filePath);
    std::filesystem::path parent = p.parent_path();
    if (parent.empty()) return true;
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
    return !ec;
}

inline void WriteUtf8File(const std::wstring& path, const std::string& content)
{
    std::ofstream out(path, std::ios::binary);
    out.write(content.data(), (std::streamsize)content.size());
}

inline bool ReadUtf8File(const std::wstring& path, std::string& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

// Extract a zip into destDir using miniz. Skips ".." traversal entries. Returns false on failure.
inline bool ExtractZip(const std::string& zipPathUtf8, const std::wstring& destDir)
{
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_file(&zip, zipPathUtf8.c_str(), 0))
    {
        spdlog::error("[bootstrap] mz_zip_reader_init_file FAILED: {}", zipPathUtf8);
        return false;
    }

    mz_uint numFiles = mz_zip_reader_get_num_files(&zip);
    bool ok = true;
    for (mz_uint i = 0; i < numFiles; i++)
    {
        mz_zip_archive_file_stat st;
        memset(&st, 0, sizeof(st));
        if (!mz_zip_reader_file_stat(&zip, i, &st))
        {
            ok = false;
            break;
        }

        char name[512];
        if (!mz_zip_reader_get_filename(&zip, i, name, sizeof(name)))
        {
            ok = false;
            break;
        }

        std::string rel(name);
        if (rel.empty() || rel.find("..") != std::string::npos)
            continue; // skip traversal paths

        std::wstring outPath = destDir + L"\\" + Utf8ToWide(rel);

        if (mz_zip_reader_is_file_a_directory(&zip, i))
        {
            std::filesystem::create_directories(outPath);
            continue;
        }

        if (!CreateParentsForFile(outPath))
        {
            spdlog::error("[bootstrap] mkdir FAILED for {}", rel);
            ok = false;
            break;
        }

        size_t size = (size_t)st.m_uncomp_size;
        std::vector<uint8_t> data(size);
        if (size > 0 && !mz_zip_reader_extract_to_mem(&zip, i, data.data(), size, 0))
        {
            spdlog::error("[bootstrap] extract FAILED for {}", rel);
            ok = false;
            break;
        }

        FILE* f = _wfopen(outPath.c_str(), L"wb");
        if (!f)
        {
            spdlog::error("[bootstrap] open FAILED for {}", rel);
            ok = false;
            break;
        }
        size_t written = size > 0 ? fwrite(data.data(), 1, size, f) : 0;
        fclose(f);
        if (written != size)
        {
            spdlog::error("[bootstrap] write FAILED for {}", rel);
            ok = false;
            break;
        }

        if ((i % 200) == 0)
            spdlog::info("[bootstrap] extracted {}/{} files", (int)i, (int)numFiles);
    }

    mz_zip_reader_end(&zip);
    return ok;
}

inline bool DirectoryHasData(const std::wstring& systemDir)
{
    if (std::filesystem::exists(systemDir + L"\\scummvm.ini"))
        return true;
    std::error_code ec;
    std::filesystem::directory_iterator it(systemDir, ec);
    if (ec)
        return false;
    int count = 0;
    for (auto& e : it)
    {
        (void)e;
        if (++count >= 3)
            return true;
    }
    return count > 0;
}

// Stage zipPath into systemDir. Version-gated via .scummvm-ready; preserves existing scummvm.ini.
inline bool StageZipIfNeeded(const std::wstring& zipPath, const std::wstring& systemDir,
                             const std::wstring& flagValue, bool gateByVersion,
                             bool* outExtracted = nullptr)
{
    if (outExtracted) *outExtracted = false;
    std::wstring flagPath = systemDir + L"\\.scummvm-ready";

    bool needExtract = !std::filesystem::exists(flagPath);
    if (gateByVersion && std::filesystem::exists(flagPath))
    {
        std::string flagContent;
        if (ReadUtf8File(flagPath, flagContent))
        {
            std::wstring flagW = Utf8ToWide(flagContent);
            if (flagW != flagValue)
            {
                spdlog::info("[bootstrap] app version changed ({} -> {}), re-staging", flagW, flagValue);
                needExtract = true;
            }
        }
    }

    if (!needExtract && !DirectoryHasData(systemDir))
    {
        spdlog::info("[bootstrap] system dir exists but is empty — re-staging");
        needExtract = true;
    }

    if (!std::filesystem::exists(zipPath))
    {
        spdlog::error("[bootstrap] scummvm.zip MISSING at {}", zipPath);
        return false;
    }

    // Preserve user scummvm.ini across version re-staging!
    std::wstring iniPath = systemDir + L"\\scummvm.ini";
    std::string preservedIni;
    bool hadIni = ReadUtf8File(iniPath, preservedIni);

    if (needExtract)
    {
        spdlog::info("[bootstrap] extracting scummvm.zip -> {}", systemDir);
        BootTrace(L"bootstrap: extract start");
        std::wstring tmpDir = systemDir + L".tmp";
        std::error_code ec;
        std::filesystem::remove_all(tmpDir, ec);

        std::string zipPathUtf8;
        {
            int n = WideCharToMultiByte(CP_UTF8, 0, zipPath.c_str(), (int)zipPath.size(), nullptr, 0, nullptr, nullptr);
            std::string zp(n > 0 ? (size_t)n : 0, '\0');
            if (n > 0)
                WideCharToMultiByte(CP_UTF8, 0, zipPath.c_str(), (int)zipPath.size(), &zp[0], n, nullptr, nullptr);
            zipPathUtf8 = zp;
        }

        bool ok = ExtractZip(zipPathUtf8, tmpDir);
        if (ok)
        {
            std::filesystem::remove_all(systemDir, ec);
            std::filesystem::rename(tmpDir, systemDir, ec);
            if (ec)
            {
                spdlog::error("[bootstrap] rename {} -> {} failed", tmpDir, systemDir);
                BootTrace(L"bootstrap: rename FAILED");
                ok = false;
            }
        }
        else
        {
            BootTrace(L"bootstrap: extract FAILED");
        }
        if (!ok)
        {
            std::filesystem::remove_all(tmpDir, ec);
            spdlog::error("[bootstrap] staging FAILED — falling back to existing dir if present");
            return false;
        }
        BootTrace(L"bootstrap: extract ok");
        if (outExtracted) *outExtracted = true;
    }

    if (hadIni)
    {
        WriteUtf8File(iniPath, preservedIni);
        spdlog::info("[bootstrap] scummvm.ini preserved across staging");
    }
    else if (!std::filesystem::exists(iniPath))
    {
        WriteUtf8File(iniPath,
            "[scummvm]\n"
            "gui_theme=scummremastered\n"
            "gui_scale=150\n"
            "aspect_ratio=true\n"
            "filtering=true\n"
            "stretch_mode=center\n"
            "fullscreen=true\n"
            "gfx_mode=normal\n"
            "scalermode=2xSaI\n"
            "shader=\n"
            );
        spdlog::info("[bootstrap] scummvm.ini written (first run)");
    }
    else
    {
        spdlog::info("[bootstrap] scummvm.ini present — keeping user config");
    }

    WriteUtf8File(flagPath, std::string(flagValue.begin(), flagValue.end()));
    spdlog::info("[bootstrap] ready flag written");
    return true;
}
} // namespace bootstrap_detail
} // namespace scummvm_uwp
