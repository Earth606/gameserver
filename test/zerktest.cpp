// Unique zerk switch test: copies the real SR_GameServer.exe sections to their addresses (image base 0x480000)
// inside a big zeroed array of this exe (linked at 0x400000), loads zerktest\dbghelp.dll with its own ini, and checks
// that 0x494017 is patched at load and stays patched: an old no_zerk=0 line in the ini is ignored. Nothing from the copy runs.
#include <windows.h>
#include <stdio.h>
#include <string.h>

static BYTE g_image[0xE00000];   // bss: starts below 0x481000 and covers the whole GameServer image

static void WriteIni(const char* path, int noZerk)
{
    FILE* f = nullptr; fopen_s(&f, path, "w");
    // closed SQL port: the silk part stays idle; only [unique] matters here
    fprintf(f, "[silk]\nenabled=0\n[sql]\nconn=DRIVER={ODBC Driver 17 for SQL Server};SERVER=127.0.0.1,1;UID=x;PWD=x;\n"
               "[unique]\nhide_notice=0\nno_zerk=%d\n", noZerk);
    fclose(f);
}

static const char* State()
{
    const BYTE* p = (const BYTE*)0x494017;
    static const BYTE orig[4] = { 0x85, 0xED, 0x74, 0x07 }, patch[4] = { 0x31, 0xFF, 0xEB, 0x0C };
    if (!memcmp(p, patch, 4)) return "PATCHED (31 FF EB 0C)";
    if (!memcmp(p, orig, 4)) return "original (85 ED 74 07)";
    return "UNEXPECTED";
}

int main()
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
    printf("copied %d sections, base 0x%08lX; before load: %s\n", nt->FileHeader.NumberOfSections, base, State());

    CreateDirectoryA("zerktest", nullptr);
    CopyFileA("..\\bin\\dbghelp.dll", "zerktest\\dbghelp.dll", FALSE);
    char ini[MAX_PATH]; GetFullPathNameA("zerktest\\dbghelp.ini", MAX_PATH, ini, nullptr);
    DeleteFileA("zerktest\\GS_silk.log");
    WriteIni(ini, 0);
    HMODULE h = LoadLibraryA("zerktest\\dbghelp.dll");
    if (!h) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }
    int fails = 0;
    const char* a = State(); printf("after load (ini no_zerk=0): %s\n", a); fails += strncmp(a, "PATCHED", 7) != 0;
    Sleep(1500); WriteIni(ini, 0); Sleep(7000);
    a = State(); printf("after ini re-read:          %s\n", a); fails += strncmp(a, "PATCHED", 7) != 0;
    const BYTE* r = (const BYTE*)0x49401B;
    printf("rest of the branch untouched: %s\n", (r[0] == 0xC7 && r[7] == 0xBF) ? "yes" : "NO");
    bool cellKept = *(const DWORD*)(0xC5F653 + 2) == 0xDC1230 && *(const double*)0xE3B378 == -320.0;   // no cell= -> unchanged
    printf("sight cell unchanged without cell=: %s\n", cellKept ? "yes" : "NO"); fails += !cellKept;
    printf("%s\n", fails ? "FAILED" : "ALL OK");
    return fails;
}
