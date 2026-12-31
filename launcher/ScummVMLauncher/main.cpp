#include "pch.h"
#include "App.h"
#include "Bootstrap.h"
#include "SDL2/SDL.h"

#include <appmodel.h>
#pragma comment(lib, "onecoreuap.lib")

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <windows.ui.core.h>
#include <windows.devices.input.h>

using namespace Windows::ApplicationModel::Core;
using namespace scummvm_uwp;

// Forward declaration — defined in SdlMain.cpp (compiled without /ZW)
extern "C" int sdl_main(int argc, char* argv[]);

// Bridge: SdlMain.cpp (no /ZW) calls Bootstrap via this C-linkage wrapper
// (main.cpp is compiled with /ZW, so Bootstrap name mangling matches).
extern "C" bool Bootstrap_Run()
{
    return Bootstrap::Run();
}

// Bridge: SDL2/WinRT only calls CoreWindow::Activate() from its Activated
// handler, which fires on the first event pump — i.e. after the whole boot.
// Without a debugger the Xbox PLM kills an app whose window is not activated
// in time (DISCOVERIES §18), so sdl_main activates the window up front.
extern "C" void WinRT_ActivateWindow()
{
    try
    {
        auto window = Windows::UI::Core::CoreWindow::GetForCurrentThread();
        if (window)
        {
            window->Activate();
            BootTrace(L"CoreWindow activated");
        }
        else
        {
            BootTrace(L"CoreWindow activate: no window on this thread");
        }
    }
    catch (...)
    {
        BootTrace(L"CoreWindow activate: exception");
    }
}

// Bridge: log the app memory budget. On Xbox an "App"-type package is capped at
// 1 GB (Game: 5 GB) and the cap is NOT enforced under the VS debugger —
// another debugger-only difference (docs/XBOX-TILE-LAUNCH-KILL.md).
extern "C" void WinRT_LogMemory(const char* tag)
{
    try
    {
        using Windows::System::MemoryManager;
        unsigned long long usage = MemoryManager::AppMemoryUsage;
        unsigned long long limit = MemoryManager::AppMemoryUsageLimit;
        spdlog::info("[mem] {} usage={}MB limit={}MB", tag ? tag : "?",
            (unsigned long long)(usage >> 20), (unsigned long long)(limit >> 20));
    }
    catch (...)
    {
        spdlog::warn("[mem] {} MemoryManager unavailable", tag ? tag : "?");
    }
}

namespace
{
std::mutex g_protocolMutex;
Platform::String^ g_launchOnExit = L"";
std::atomic<bool> g_forceExitRequested{ false };
std::atomic<bool> g_windowVisible{ true };

std::string WideToUtf8(std::wstring_view ws)
{
    if (ws.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), &out[0], len, nullptr, nullptr);
    return out;
}

bool IsValidLaunchUriW(std::wstring_view uri)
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

std::wstring ParseScummProtocolCmdW(std::wstring_view cmd)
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

std::wstring ApplyProtocolArgs(Windows::ApplicationModel::Activation::IActivatedEventArgs^ args)
{
    using namespace Windows::ApplicationModel::Activation;
    if (!args || args->Kind != ActivationKind::Protocol)
        return {};

    try
    {
        auto protocolArgs = safe_cast<ProtocolActivatedEventArgs^>(args);
        auto query = protocolArgs->Uri->QueryParsed;
        bool sawCmd = false;
        bool sawExit = false;
        std::wstring gamePath;
        Platform::String^ exitUri = L"";

        for (uint32_t i = 0; i < query->Size; ++i)
        {
            auto entry = query->GetAt(i);
            if (entry->Name == L"forceExit")
            {
                g_forceExitRequested.store(true, std::memory_order_release);
                CoreApplication::Exit();
                return {};
            }
            else if (entry->Name == L"cmd")
            {
                sawCmd = true;
                gamePath = ParseScummProtocolCmdW(std::wstring_view(entry->Value->Data(), entry->Value->Length()));
            }
            else if (entry->Name == L"launchOnExit")
            {
                sawExit = true;
                std::wstring_view sv(entry->Value->Data(), entry->Value->Length());
                if (IsValidLaunchUriW(sv))
                    exitUri = entry->Value;
            }
        }

        {
            std::lock_guard<std::mutex> lk(g_protocolMutex);
            if (sawExit)
                g_launchOnExit = exitUri;
            else if (sawCmd)
                g_launchOnExit = L"";
        }
        if (!gamePath.empty())
            spdlog::info("[protocol] cmd path: {}", WideToUtf8(gamePath));
        if (exitUri && !exitUri->IsEmpty())
            spdlog::info("[protocol] launchOnExit: {}", WideToUtf8(std::wstring_view(exitUri->Data(), exitUri->Length())));
        return gamePath;
    }
    catch (...)
    {
        return {};
    }
}
} // namespace

extern "C" void WinRT_InitProtocolActivation(char* outPathBuf, size_t outPathBufSize)
{
    if (outPathBuf && outPathBufSize > 0)
        outPathBuf[0] = '\0';

    try
    {
        auto activated = Windows::ApplicationModel::AppInstance::GetActivatedEventArgs();
        std::wstring gamePath = ApplyProtocolArgs(activated);
        if (!gamePath.empty() && outPathBuf && outPathBufSize > 1)
        {
            std::string utf8 = WideToUtf8(gamePath);
            if (utf8.size() < outPathBufSize)
                memcpy(outPathBuf, utf8.c_str(), utf8.size() + 1);
        }
    }
    catch (...)
    {
    }

    try
    {
        auto window = Windows::UI::Core::CoreWindow::GetForCurrentThread();
        if (window)
        {
            g_windowVisible.store(window->Visible, std::memory_order_release);
            window->VisibilityChanged += ref new Windows::Foundation::TypedEventHandler<
                Windows::UI::Core::CoreWindow^,
                Windows::UI::Core::VisibilityChangedEventArgs^>(
                [](Windows::UI::Core::CoreWindow^, Windows::UI::Core::VisibilityChangedEventArgs^ args) {
                    g_windowVisible.store(args->Visible, std::memory_order_release);
                });
        }
    }
    catch (...)
    {
    }

    try
    {
        auto view = CoreApplication::GetCurrentView();
        if (view)
        {
            view->Activated += ref new Windows::Foundation::TypedEventHandler<
                CoreApplicationView^,
                Windows::ApplicationModel::Activation::IActivatedEventArgs^>(
                [](CoreApplicationView^, Windows::ApplicationModel::Activation::IActivatedEventArgs^ args) {
                    (void)ApplyProtocolArgs(args);
                });
        }
    }
    catch (...)
    {
    }

    try
    {
        CoreApplication::Suspending += ref new Windows::Foundation::EventHandler<
            Windows::ApplicationModel::SuspendingEventArgs^>(
            [](Platform::Object^, Windows::ApplicationModel::SuspendingEventArgs^ args) {
                if (!g_windowVisible.load(std::memory_order_acquire))
                    return;
                Platform::String^ target = L"";
                {
                    std::lock_guard<std::mutex> lk(g_protocolMutex);
                    target = g_launchOnExit;
                    g_launchOnExit = L"";
                }
                if (!target || target->IsEmpty())
                    return;
                auto deferral = args->SuspendingOperation->GetDeferral();
                try
                {
                    auto uri = ref new Windows::Foundation::Uri(target);
                    auto op = Windows::System::Launcher::LaunchUriAsync(uri);
                    op->Completed = ref new Windows::Foundation::AsyncOperationCompletedHandler<bool>(
                        [deferral](Windows::Foundation::IAsyncOperation<bool>^, Windows::Foundation::AsyncStatus) {
                            deferral->Complete();
                        });
                }
                catch (...)
                {
                    deferral->Complete();
                }
            });
    }
    catch (...)
    {
    }
}

extern "C" bool WinRT_IsForceExitRequested()
{
    return g_forceExitRequested.load(std::memory_order_acquire);
}

extern "C" void WinRT_ReturnToFrontendOnExit()
{
    Platform::String^ target = L"";
    {
        std::lock_guard<std::mutex> lk(g_protocolMutex);
        target = g_launchOnExit;
        g_launchOnExit = L"";
    }
    if (!target || target->IsEmpty())
        return;

    spdlog::info("[protocol] returning to frontend: {}", WideToUtf8(std::wstring_view(target->Data(), target->Length())));
    try
    {
        auto done = std::make_shared<std::atomic<bool>>(false);
        auto op = Windows::System::Launcher::LaunchUriAsync(ref new Windows::Foundation::Uri(target));
        op->Completed = ref new Windows::Foundation::AsyncOperationCompletedHandler<bool>(
            [done](Windows::Foundation::IAsyncOperation<bool>^, Windows::Foundation::AsyncStatus) {
                done->store(true, std::memory_order_release);
                CoreApplication::Exit();
            });
        const ULONGLONG deadline = GetTickCount64() + 3000;
        auto window = Windows::UI::Core::CoreWindow::GetForCurrentThread();
        while (!done->load(std::memory_order_acquire) && GetTickCount64() < deadline)
        {
            if (window)
                window->Dispatcher->ProcessEvents(Windows::UI::Core::CoreProcessEventsOption::ProcessAllIfPresent);
            Sleep(10);
        }
    }
    catch (...)
    {
    }
    CoreApplication::Exit();
}

// Implemented in SdlMain.cpp (no /ZW): feed the libretro core.
extern "C" void MouseInput_SetDelta(int dx, int dy);
extern "C" void MouseInput_SetButton(unsigned btn, int down);
extern "C" void MouseInput_SetWheel(int delta);

// Physical mouse bridge. CoreWindow pointer events deliver buttons/wheel and
// absolute position (fallback delta); MouseDevice delivers raw relative deltas
// (no screen-edge clamp). On Xbox the shell only delivers these under a
// mouse-allowlisted identity (Microsoft Edge spoof, see docs/).
ref class MouseInputSink sealed
{
public:
    void Attach()
    {
        using Windows::UI::Core::CoreWindow;
        using Windows::UI::Core::PointerEventArgs;
        using Windows::Devices::Input::MouseDevice;
        using Windows::Devices::Input::MouseEventArgs;
        using Windows::Devices::Input::MouseCapabilities;
        using Windows::Foundation::TypedEventHandler;

        try
        {
            auto caps = ref new MouseCapabilities();
            spdlog::info("[mouse] MousePresent={}", caps->MousePresent ? 1 : 0);
        }
        catch (Platform::Exception^ ex)
        {
            spdlog::warn("[mouse] MouseCapabilities failed hr=0x{:08X}", (unsigned)ex->HResult);
        }

        auto window = CoreWindow::GetForCurrentThread();
        if (window)
        {
            window->PointerMoved += ref new TypedEventHandler<CoreWindow^, PointerEventArgs^>(
                this, &MouseInputSink::OnPointerMoved);
            window->PointerPressed += ref new TypedEventHandler<CoreWindow^, PointerEventArgs^>(
                this, &MouseInputSink::OnPointerPressed);
            window->PointerReleased += ref new TypedEventHandler<CoreWindow^, PointerEventArgs^>(
                this, &MouseInputSink::OnPointerReleased);
            window->PointerWheelChanged += ref new TypedEventHandler<CoreWindow^, PointerEventArgs^>(
                this, &MouseInputSink::OnPointerWheelChanged);
            window->PointerEntered += ref new TypedEventHandler<CoreWindow^, PointerEventArgs^>(
                this, &MouseInputSink::OnPointerEntered);
            spdlog::info("[mouse] CoreWindow pointer handlers attached");
        }
        else
        {
            spdlog::warn("[mouse] CoreWindow::GetForCurrentThread returned null");
        }

        try
        {
            auto mouse = MouseDevice::GetForCurrentView();
            if (mouse)
            {
                mouse->MouseMoved += ref new TypedEventHandler<MouseDevice^, MouseEventArgs^>(
                    this, &MouseInputSink::OnRawMouseMoved);
                spdlog::info("[mouse] MouseDevice raw handler attached");
            }
            else
            {
                spdlog::warn("[mouse] MouseDevice::GetForCurrentView returned null");
            }
        }
        catch (Platform::Exception^ ex)
        {
            spdlog::warn("[mouse] MouseDevice unavailable hr=0x{:08X}", (unsigned)ex->HResult);
        }
        catch (...)
        {
            spdlog::warn("[mouse] MouseDevice unavailable (exception)");
        }
    }

private:
    void UpdateButtons(Windows::UI::Input::PointerPointProperties^ props)
    {
        bool left = props->IsLeftButtonPressed;
        bool right = props->IsRightButtonPressed;
        bool middle = props->IsMiddleButtonPressed;
        if (left != _left)
        {
            _left = left;
            spdlog::info("[mouse] button L {}", left ? "down" : "up");
            MouseInput_SetButton(0, left ? 1 : 0);
        }
        if (right != _right)
        {
            _right = right;
            spdlog::info("[mouse] button R {}", right ? "down" : "up");
            MouseInput_SetButton(1, right ? 1 : 0);
        }
        if (middle != _middle)
        {
            _middle = middle;
            spdlog::info("[mouse] button M {}", middle ? "down" : "up");
            MouseInput_SetButton(2, middle ? 1 : 0);
        }
    }

    // MouseDevice raw delta path (preferred: no screen-edge clamp).
    void OnRawMouseMoved(Windows::Devices::Input::MouseDevice^ sender,
        Windows::Devices::Input::MouseEventArgs^ args)
    {
        int dx = args->MouseDelta.X;
        int dy = args->MouseDelta.Y;
        if (!_rawSeen)
        {
            _rawSeen = true;
            spdlog::info("[mouse] raw first delta dx={} dy={}", dx, dy);
        }
        _rawCount++;
        if ((_rawCount % 300) == 0)
            spdlog::info("[mouse] raw events={} last dx={} dy={}", _rawCount, dx, dy);
        if (dx || dy) MouseInput_SetDelta(dx, dy);
    }

    // Finger/touch click, and absolute-position fallback while raw is silent.
    void OnPointerMoved(Windows::UI::Core::CoreWindow^ sender,
        Windows::UI::Core::PointerEventArgs^ args)
    {
        auto pt = args->CurrentPoint;
        UpdateButtons(pt->Properties);
        auto pos = pt->Position;
        _pointerCount++;
        if (_pointerCount == 1)
            spdlog::info("[mouse] first pointer event type={}",
                (int)pt->PointerDevice->PointerDeviceType);
        if (_pointerCount <= 3 || (_pointerCount % 300) == 0)
            spdlog::info("[mouse] pointer moved #{} x={:.1f} y={:.1f} raw={}",
                _pointerCount, pos.X, pos.Y, _rawSeen ? 1 : 0);
        if (!_rawSeen)
        {
            if (_hasLastAbs)
            {
                int dx = (int)(pos.X - _lastAbsX);
                int dy = (int)(pos.Y - _lastAbsY);
                if (dx || dy) MouseInput_SetDelta(dx, dy);
            }
            _lastAbsX = pos.X;
            _lastAbsY = pos.Y;
            _hasLastAbs = true;
        }
    }

    void OnPointerPressed(Windows::UI::Core::CoreWindow^ sender,
        Windows::UI::Core::PointerEventArgs^ args)
    {
        UpdateButtons(args->CurrentPoint->Properties);
    }

    void OnPointerReleased(Windows::UI::Core::CoreWindow^ sender,
        Windows::UI::Core::PointerEventArgs^ args)
    {
        UpdateButtons(args->CurrentPoint->Properties);
    }

    void OnPointerEntered(Windows::UI::Core::CoreWindow^ sender,
        Windows::UI::Core::PointerEventArgs^ args)
    {
        auto pt = args->CurrentPoint;
        spdlog::info("[mouse] pointer entered type={} x={:.1f} y={:.1f}",
            (int)pt->PointerDevice->PointerDeviceType, pt->Position.X, pt->Position.Y);
    }

    void OnPointerWheelChanged(Windows::UI::Core::CoreWindow^ sender,
        Windows::UI::Core::PointerEventArgs^ args)
    {
        auto props = args->CurrentPoint->Properties;
        UpdateButtons(props);
        int delta = props->MouseWheelDelta;
        if (delta)
        {
            _wheelCount++;
            if (_wheelCount <= 5 || (_wheelCount % 100) == 0)
                spdlog::info("[mouse] wheel #{} delta={}", _wheelCount, delta);
            MouseInput_SetWheel(delta > 0 ? 1 : -1);
        }
    }

    bool _rawSeen = false;
    bool _hasLastAbs = false;
    bool _left = false, _right = false, _middle = false;
    float _lastAbsX = 0.0f, _lastAbsY = 0.0f;
    unsigned _rawCount = 0, _pointerCount = 0, _wheelCount = 0;
};

static MouseInputSink^ g_mouseSink = nullptr;

extern "C" void WinRT_InitMouseInput()
{
    try
    {
        wchar_t pfn[256] = { 0 };
        UINT32 pfnLen = 255;
        if (GetPackageFamilyName(GetCurrentProcess(), &pfnLen, pfn) == ERROR_SUCCESS)
            spdlog::info("[mouse] package PFN={}", spdlog::detail::utf8_from_wide(pfn).c_str());
        else
            spdlog::warn("[mouse] GetPackageFamilyName failed err={}", GetLastError());
    }
    catch (...) {}

    try
    {
        if (!g_mouseSink)
            g_mouseSink = ref new MouseInputSink();
        g_mouseSink->Attach();
    }
    catch (Platform::Exception^ ex)
    {
        spdlog::warn("[mouse] init failed hr=0x{:08X}", (unsigned)ex->HResult);
    }
    catch (...)
    {
        spdlog::warn("[mouse] init failed (exception)");
    }
}

// OutputDebugString raises DBG_PRINTEXCEPTION_C/_WIDE_C. With a debugger the
// debugger consumes it before any SEH dispatch; without one the system walks
// the SEH frames. The core runs ScummVM (and all its GL → Mesa calls) on a
// libco amd64 stack that is outside the TEB stack limits, so that frame walk
// fails (EXCEPTION_STACK_INVALID) and the process dies silently — no
// unhandled-exception filter runs. Mesa's os_log_message calls
// OutputDebugStringA unconditionally. Vectored handlers run before the frame
// walk, so consuming these codes here makes ODS a no-op anywhere.
// Same codes as the proven fix in 226d29f (App.cpp, now dead code).
static LONG NTAPI ConsumeDebugPrintException(PEXCEPTION_POINTERS ep)
{
    if (ep && ep->ExceptionRecord)
    {
        DWORD code = ep->ExceptionRecord->ExceptionCode;
        if (code == 0x40010006 || code == 0x40010007 || code == 0x4001000A)
            return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static std::wstring LocalStateDir()
{
    try
    {
        auto p = Windows::Storage::ApplicationData::Current->LocalFolder->Path->Data();
        return std::wstring(p);
    }
    catch (...) { return L""; }
}

// Resolve the single shared log file (LocalState\scummvm-debug.log) as early
// as possible. ApplicationData LocalFolder is the proven path; a Win32
// fallback (LOCALAPPDATA + package family name) covers the case where the
// app-data context is not ready yet. Only a path that probe-opens is accepted.
static std::wstring ResolveLogPath()
{
    std::wstring dir = LocalStateDir();

    if (dir.empty())
    {
        wchar_t fam[256] = { 0 };
        UINT32 len = 255;
        if (GetPackageFamilyName(GetCurrentProcess(), &len, fam) == ERROR_SUCCESS)
        {
            wchar_t base[512] = { 0 };
            DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, 511);
            if (n > 0 && n < 512)
                dir = std::wstring(base) + L"\\Packages\\" + fam + L"\\LocalState";
        }
    }

    if (dir.empty())
        return L"";

    std::wstring path = dir + L"\\scummvm-debug.log";
    std::ofstream probe(path, std::ios::binary | std::ios::app);
    return probe ? path : L"";
}

static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ep)
{
    std::wstring p = spdlog::g_logPath.empty()
        ? (LocalStateDir() + L"\\scummvm-debug.log")
        : spdlog::g_logPath;
    std::ofstream f(p, std::ios::app);
    if (f)
    {
        char mod[MAX_PATH] = { 0 };
        HMODULE h = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCSTR)ep->ExceptionRecord->ExceptionAddress, &h);
        if (h)
            GetModuleFileNameA(h, mod, MAX_PATH);
        f << "CRASH code=0x" << std::hex << ep->ExceptionRecord->ExceptionCode
          << " addr=0x" << ep->ExceptionRecord->ExceptionAddress
          << " thread=0x" << std::hex << GetCurrentThreadId()
          << " mod=" << (mod[0] ? mod : "?") << "\n";
        f.flush();
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

ref class Direct3DApplicationSource sealed : Windows::ApplicationModel::Core::IFrameworkViewSource
{
public:
    virtual Windows::ApplicationModel::Core::IFrameworkView^ CreateView()
    {
        return ref new App();
    }
};

[Platform::MTAThread]
int main(Platform::Array<Platform::String^>^ args)
{
    std::wstring logPath = ResolveLogPath();
    if (!logPath.empty())
    {
        LogInit(logPath.c_str());
        ::OutputDebugStringW((L"scummvm-debug.log -> " + logPath + L"\n").c_str());
    }

    SetUnhandledExceptionFilter(CrashFilter);
    BootTrace(L"main enter — " FRONTEND_VERSION);

    // First in the chain (1) so no other VEH sees ODS exceptions first.
    // Resolved dynamically, same as the old App.cpp (UWP partition headers).
    typedef LONG(NTAPI* PVectHandlerFn)(PEXCEPTION_POINTERS);
    typedef PVOID(WINAPI* PAddVectoredFn)(ULONG, PVectHandlerFn);
    PAddVectoredFn addVeh = (PAddVectoredFn)GetProcAddress(
        GetModuleHandleW(L"kernel32.dll"), "AddVectoredExceptionHandler");
    if (addVeh && addVeh(1, ConsumeDebugPrintException))
        BootTrace(L"VEH: ODS consumer installed");
    else
        BootTrace(L"VEH: ODS consumer FAILED to install");
    BootTrace(IsDebuggerPresent() ? L"debugger: PRESENT" : L"debugger: absent");

    // GL mode: delegate entire lifecycle to SDL_WinRTRunApp.
    // SDL creates its own CoreWindow + IFrameworkView, calls sdl_main (in SdlMain.cpp).
    // Our Direct3DApplicationSource/App are never used — SDL owns the event loop.
    BootTrace(L"SDL_WinRTRunApp start");
    int result = SDL_WinRTRunApp(sdl_main, nullptr);
    BootTrace(L"main exit after SDL_WinRTRunApp");
    return result;
}
