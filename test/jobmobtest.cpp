// Job EXP from monsters test: copies the real SR_GameServer.exe to its addresses (like zerktest), loads the DLL and calls
// what 0x5BD598 calls with fake characters of every job type, for the ini off / on / missing.
#include <windows.h>
#include <stdio.h>
#include <string.h>
static BYTE g_image[0xE00000];
static BYTE g_job;
static BYTE __fastcall FakeJob(void*, void*) { return g_job; }
static void WriteIni(const char* path, const char* job)
{
    FILE* f = nullptr; fopen_s(&f, path, "w");
    fprintf(f, "[silk]\nenabled=0\n[sql]\nconn=DRIVER={ODBC Driver 17 for SQL Server};SERVER=127.0.0.1,1;UID=x;PWD=x;\n%s", job);
    fclose(f);
}
static int Ask(BYTE job)
{
    static void* vt[0x120]; vt[0x11C / 4] = (void*)&FakeJob;
    static void* owner[4]; owner[0] = vt;
    static void* mgr[4]; mgr[0] = owner; g_job = job;
    DWORD to = 0x5BD598 + 5 + *(DWORD*)0x5BD599;
    return ((int(__fastcall*)(void*, void*))to)(mgr, nullptr);
}
static int Check(const char* what, const int want[5])
{
    static const BYTE jobs[5] = { 0, 1, 2, 3, 0xFF }; int bad = 0;
    printf("%-34s", what);
    for (int i = 0; i < 5; i++) { int g = Ask(jobs[i]); printf(" job%u=%d%s", jobs[i], g, g == want[i] ? "" : "(BAD)"); bad += g != want[i]; }
    printf("\n"); return bad;
}

// jobmobtest.exe none = an ini without [job] (v7.6: original game, not hooked)
int main(int argc, char**)
{
    DWORD lo = (DWORD)g_image, hi = lo + sizeof(g_image);
    printf("array 0x%08lX-0x%08lX\n", lo, hi);
    FILE* f = nullptr; fopen_s(&f, "C:\\Users\\Administrator\\Desktop\\Joymax_Bins\\GameServer\\GS1\\SR_GameServer.exe", "rb");
    if (!f) { printf("cannot open SR_GameServer.exe\n"); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    BYTE* file = (BYTE*)malloc(n); fread(file, 1, n, f); fclose(f);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(file + ((IMAGE_DOS_HEADER*)file)->e_lfanew);
    DWORD base = nt->OptionalHeader.ImageBase;
    IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        DWORD va = base + s[i].VirtualAddress, len = min(s[i].SizeOfRawData, s[i].Misc.VirtualSize);
        if (va < lo || va + max(s[i].Misc.VirtualSize, len) > hi) { printf("section %.8s 0x%08lX outside the array\n", s[i].Name, va); return 1; }
        memcpy((void*)va, file + s[i].PointerToRawData, len);
    }
    printf("copied %d sections, base 0x%08lX\n", nt->FileHeader.NumberOfSections, base);
    DWORD op; VirtualProtect(g_image, sizeof(g_image), PAGE_EXECUTE_READWRITE, &op);
    static BYTE before[0x92C000]; memcpy(before, (void*)0x481000, sizeof(before));

    CreateDirectoryA("jobmobtest", nullptr);
    CopyFileA("..\\bin\\dbghelp.dll", "jobmobtest\\dbghelp.dll", FALSE);
    char ini[MAX_PATH]; GetFullPathNameA("jobmobtest\\dbghelp.ini", MAX_PATH, ini, nullptr);
    DeleteFileA("jobmobtest\\GS_silk.log");
    static const int orig[5] = { 0, 1, 1, 0, 0 }, off[5] = { 0, 0, 0, 0, 0 }, hunter[5] = { 0, 1, 0, 0, 0 };
    int fails = Check("original game", orig);
    WriteIni(ini, argc > 1 ? "" : "[job]\nmonster_exp_hunter=0\nmonster_exp_thief=0\n");
    HMODULE h = LoadLibraryA("jobmobtest\\dbghelp.dll");
    if (!h) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }
    if (argc > 1) {
        fails += Check("no [job] section", orig);
        bool same = memcmp(before + (0x5BD000 - 0x481000), (void*)0x5BD000, 0x1000) == 0;
        printf("code %s\n%s\n", same ? "unchanged" : "CHANGED", fails || !same ? "FAILED" : "ALL OK");
        return fails || !same;
    }
    fails += Check("both 0 at start", off);
    Sleep(1500); WriteIni(ini, "[job]\nmonster_exp_hunter=1\nmonster_exp_thief=0\n"); Sleep(7000);
    fails += Check("hunter=1 thief=0", hunter);
    Sleep(1500); WriteIni(ini, "[job]\nmonster_exp_hunter=1\nmonster_exp_thief=1\n"); Sleep(7000);
    fails += Check("both 1 = original", orig);
    Sleep(1500); WriteIni(ini, "[job]\nmonster_exp_hunter=0\nmonster_exp_thief=0\n"); Sleep(7000);
    fails += Check("both 0", off);
    int n2 = 0; for (DWORD i = 0x5BD000 - 0x481000; i < 0x5BE000 - 0x481000; i++) if (before[i] != ((BYTE*)0x481000)[i]) { n2++; if (i + 0x481000 < 0x5BD599 || i + 0x481000 > 0x5BD59C) { fails++; printf("unexpected change at 0x%lX\n", i + 0x481000); } }
    printf("bytes changed near the hook: %d (only the call target)\n", n2);
    printf("%s\n", fails ? "FAILED" : "ALL OK");
    return fails;
}
