#include "../ProtocolParse.h"

#include <cassert>
#include <cstdio>

#ifdef NDEBUG
#error This test requires assertions to be enabled.
#endif

int main()
{
    using namespace scummvm_uwp;

    // Standard LaunchPass / RetroPass / ES-DE protocol cmd formats
    assert(ParseScummProtocolCmdW(LR"(scummvm.exe "E:\Games\ScummVM\monkey.scummvm")") ==
           LR"(E:\Games\ScummVM\monkey.scummvm)");
    assert(ParseScummProtocolCmdW(LR"(ScummVMLauncher.EXE "D:\ROMs\Day of the Tentacle\dott.scummvm")") ==
           LR"(D:\ROMs\Day of the Tentacle\dott.scummvm)");
    assert(ParseScummProtocolCmdW(LR"(scummvm "E:\ScummVM\grim.scummvm")") ==
           LR"(E:\ScummVM\grim.scummvm)");
    assert(ParseScummProtocolCmdW(LR"(scummvmlauncher "E:\ScummVM\mi2.scummvm")") ==
           LR"(E:\ScummVM\mi2.scummvm)");

    // Flags and explicit path options
    assert(ParseScummProtocolCmdW(LR"(scummvm.exe --fullscreen -p "E:\Games\Monkey Island")") ==
           LR"(E:\Games\Monkey Island)");
    assert(ParseScummProtocolCmdW(LR"(scummvm.exe --path=E:\Games\MI1)") ==
           LR"(E:\Games\MI1)");
    assert(ParseScummProtocolCmdW(LR"(scummvm.exe -e "E:\Games\Sam & Max\samnmax.scummvm")") ==
           LR"(E:\Games\Sam & Max\samnmax.scummvm)");
    assert(ParseScummProtocolCmdW(LR"(scummvm.exe "--exec=E:\Games\Full Throttle\ft.scummvm")") ==
           LR"(E:\Games\Full Throttle\ft.scummvm)");
    assert(ParseScummProtocolCmdW(LR"(scummvm.exe -- -weird-name.scummvm)") ==
           LR"(-weird-name.scummvm)");

    // Direct / unquoted paths
    assert(ParseScummProtocolCmdW(LR"("E:\Games\Loom\loom.scummvm")") == LR"(E:\Games\Loom\loom.scummvm)");
    assert(ParseScummProtocolCmdW(LR"(E:\Games\loom.scummvm)") == LR"(E:\Games\loom.scummvm)");
    assert(ParseScummProtocolCmdW(LR"(scummvm.exe E:\Games\Indiana Jones\atlantis.scummvm)") ==
           LR"(E:\Games\Indiana Jones\atlantis.scummvm)");

    // Unicode + UTF-8 conversion
    assert(WideToUtf8(L"") == "");
    assert(WideToUtf8(L"Caf\u00E9") == "Caf\xC3\xA9");
    assert(ParseScummProtocolCmdW(L"scummvm.exe \"E:\\Games\\Caf\u00E9.scummvm\"") ==
           L"E:\\Games\\Caf\u00E9.scummvm");

    // Empty / invalid inputs
    assert(ParseScummProtocolCmdW(L"").empty());
    assert(ParseScummProtocolCmdW(L"   ").empty());
    assert(ParseScummProtocolCmdW(L"scummvm.exe").empty());
    assert(ParseScummProtocolCmdW(L"scummvm.exe --fullscreen -p").empty());
    assert(ParseScummProtocolCmdW(std::wstring_view(L"scummvm.exe \"a\0b\"", 16)).empty());

    // URI validation
    assert(IsValidLaunchUriW(L"LaunchPass:"));
    assert(IsValidLaunchUriW(L"retropass:"));
    assert(IsValidLaunchUriW(L"es-de+uwp.v1://home"));
    assert(!IsValidLaunchUriW(L""));
    assert(!IsValidLaunchUriW(L"LaunchPass"));
    assert(!IsValidLaunchUriW(L":missing"));
    assert(!IsValidLaunchUriW(L"9bad:"));
    assert(!IsValidLaunchUriW(L"bad_scheme:"));
    assert(!IsValidLaunchUriW(L"launch pass:"));
    assert(!IsValidLaunchUriW(L"launch:\n"));

    std::puts("PASS: scummvm protocol");
    return 0;
}
