#include "pch.h"
#include "Bootstrap.h"
#include "BootstrapLogic.h"
#include "DataPaths.h"

#include <filesystem>
#include <Windows.Storage.h>
#include <Windows.ApplicationModel.h>
#include <windows.h>

using namespace Windows::ApplicationModel;
using namespace Windows::Storage;

namespace fs = std::filesystem;

namespace scummvm_uwp
{
    namespace
    {
        std::wstring GetAppVersionString()
        {
            PackageVersion v = Package::Current->Id->Version;
            wchar_t buf[48];
            swprintf_s(buf, L"%u.%u.%u.%u", v.Major, v.Minor, v.Build, v.Revision);
            return std::wstring(buf);
        }
    }

    std::wstring Bootstrap::LocalStateDir()
    {
        return std::wstring(ApplicationData::Current->LocalFolder->Path->Data());
    }

    std::wstring Bootstrap::InstalledLocationDir()
    {
        return std::wstring(Package::Current->InstalledLocation->Path->Data());
    }

    bool Bootstrap::FileExistsInLocalState(const wchar_t* fileName)
    {
        std::wstring path = Bootstrap::LocalStateDir() + L"\\" + fileName;
        return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    bool Bootstrap::Run()
    {
        std::wstring localState = Bootstrap::LocalStateDir();
        std::wstring systemDir = localState + L"\\system";
        std::wstring saveDir = localState + L"\\saves";
        std::error_code ec;
        fs::create_directories(systemDir, ec);
        fs::create_directories(saveDir, ec);

        spdlog::info("[bootstrap] LocalState root (system={}, saves={})", systemDir, saveDir);
        BootTrace(L"bootstrap: begin");
        std::wstring zipPath = Bootstrap::InstalledLocationDir() + L"\\system\\scummvm.zip";
        bootstrap_detail::StageZipIfNeeded(zipPath, systemDir, GetAppVersionString(), /*gateByVersion=*/true);
        BootTrace(L"bootstrap: stage done");

        DataPaths::SetPaths(systemDir, saveDir);
        spdlog::info("[bootstrap] SYSTEM_DIR={}", DataPaths::g_systemDirUtf8);
        spdlog::info("[bootstrap] SAVE_DIR={}", DataPaths::g_saveDirUtf8);
        return true;
    }
}
