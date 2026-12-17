// DungeonSight add-on: dbghelp.dll proxy for SR_GameServer.exe (32-bit) that ONLY changes dungeon sight.
//
// - Every dbghelp export is forwarded to C:\Windows\SysWOW64\dbghelp.dll (forwards.h, same as GsSilk).
// - On load it patches the 5 region-0x8001 checks so the regions in dbghelp.ini [dungeon_sight] see whole dof blocks
//   (DungeonSight.cpp; default -32733 = C9 Arena Stage when the ini or the key is missing).
// - If dbghelp_gssilk.dll is next to it (the GsSilk DLL that was dbghelp.dll before, renamed), it is loaded
//   unchanged, so the silk / other GsSilk features keep working exactly as before. One ini: dbghelp.ini, or GS_silk.ini when there is no dbghelp.ini
//   (the old GsSilk v5.3 can only read GS_silk.ini, so keep that name while chaining to it).
// Log: DungeonSight.log next to this DLL. Nothing else in the server is touched.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "forwards.h"

static char g_dir[MAX_PATH];
static char g_ini[MAX_PATH];
static char g_log[MAX_PATH];

static void Log(const char* fmt, ...)
{
    char msg[1024];
    va_list ap; va_start(ap, fmt); _vsnprintf_s(msg, _TRUNCATE, fmt, ap); va_end(ap);
    SYSTEMTIME t; GetLocalTime(&t);
    FILE* f = nullptr;
    if (fopen_s(&f, g_log, "a") == 0 && f) {
        fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d.%03d  [pid %lu]  %s\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                t.wSecond, t.wMilliseconds, GetCurrentProcessId(), msg);
        fclose(f);
    }
}

#include "DungeonSight.cpp"

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        GetModuleFileNameA(h, g_dir, MAX_PATH);
        char* slash = strrchr(g_dir, '\\');
        if (slash) slash[1] = 0;
        _snprintf_s(g_ini, _TRUNCATE, "%sdbghelp.ini", g_dir);
        if (GetFileAttributesA(g_ini) == INVALID_FILE_ATTRIBUTES)
            _snprintf_s(g_ini, _TRUNCATE, "%sGS_silk.ini", g_dir);
        _snprintf_s(g_log, _TRUNCATE, "%sDungeonSight.log", g_dir);
        Log("DungeonSight v2 loaded into %s", GetCommandLineA());
        Log("Settings file: %s", g_ini);
        InstallDungeonSight();

        char chain[MAX_PATH];
        _snprintf_s(chain, _TRUNCATE, "%sdbghelp_gssilk.dll", g_dir);
        if (GetFileAttributesA(chain) == INVALID_FILE_ATTRIBUTES) {
            Log("No dbghelp_gssilk.dll here: running alone (no GsSilk features on this GameServer)");
        } else if (LoadLibraryA(chain)) {
            Log("Loaded dbghelp_gssilk.dll (GsSilk, unchanged; see GS_silk.log)");
        } else {
            Log("FAILED to load dbghelp_gssilk.dll (error %lu): GsSilk features are OFF on this GameServer", GetLastError());
        }
    }
    return TRUE;
}
