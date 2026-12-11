// Loads bin\dbghelp.dll the way the GameServer would and checks that MiniDumpWriteDump resolves to Windows' dbghelp.
#include <windows.h>
#include <stdio.h>
int main() {
    HMODULE h = LoadLibraryA("../bin/dbghelp.dll");
    if (!h) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }
    FARPROC p = GetProcAddress(h, "MiniDumpWriteDump");
    HMODULE owner = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)p, &owner);
    char path[MAX_PATH] = {0}; GetModuleFileNameA(owner, path, MAX_PATH);
    printf("proxy %p, MiniDumpWriteDump %p in %s\n", h, p, path);
    FARPROC q = GetProcAddress(h, "SymInitialize");
    printf("SymInitialize %p\n", q);
    return (p && q) ? 0 : 2;
}
