#pragma once
// Pure UWP URI protocol activation parsing helpers (no WinRT dependencies).

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace scummvm_uwp
{
inline std::string WideToUtf8(std::wstring_view ws)
{
    if (ws.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), &out[0], len, nullptr, nullptr);
    return out;
}

inline bool IsValidLaunchUriW(std::wstring_view uri)
{
    if (uri.empty()) return false;
    const size_t colon = uri.find(L':');
    if (colon == std::wstring_view::npos || colon == 0) return false;
    if (!std::iswalpha(uri[0])) return false;
    for (size_t i = 1; i < colon; ++i)
    {
        const wchar_t c = uri[i];
        if (!std::iswalnum(c) && c != L'+' && c != L'-' && c != L'.')
            return false;
    }
    for (wchar_t c : uri)
    {
        if (c <= 0x20 || c == 0x7F)
            return false;
    }
    return true;
}

inline std::wstring ParseScummProtocolCmdW(std::wstring_view cmd)
{
    if (cmd.empty() || cmd.find(L'\0') != std::wstring_view::npos)
        return {};

    std::wistringstream stream{ std::wstring(cmd) };
    std::vector<std::wstring> args;
    for (std::wstring token; stream >> std::quoted(token, L'"', L'\0');)
    {
        if (!token.empty())
            args.push_back(std::move(token));
    }
    if (args.empty())
        return {};

    std::wstring firstLower = args.front();
    std::transform(firstLower.begin(), firstLower.end(), firstLower.begin(),
        [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    auto endsWith = [](const std::wstring& s, const std::wstring& suffix) {
        return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    if (endsWith(firstLower, L".exe") || firstLower == L"scummvm" || firstLower == L"scummvmlauncher")
    {
        args.erase(args.begin());
    }

    std::wstring path;
    bool afterDoubleDash = false;
    for (size_t i = 0; i < args.size(); ++i)
    {
        const std::wstring& arg = args[i];
        if (!afterDoubleDash)
        {
            if (arg == L"--")
            {
                afterDoubleDash = true;
                continue;
            }
            if (arg.rfind(L"--exec=", 0) == 0)
                return arg.substr(7);
            if (arg.rfind(L"--path=", 0) == 0)
                return arg.substr(7);
            if (arg == L"-e" || arg == L"--exec" || arg == L"-p" || arg == L"--path")
            {
                if (i + 1 < args.size())
                    return args[i + 1];
                continue;
            }
            if (!arg.empty() && arg[0] == L'-')
                continue;
        }
        if (!path.empty())
            path += L' ';
        path += arg;
    }
    return path;
}
} // namespace scummvm_uwp
