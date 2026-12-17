// Dungeon sight test: copies the real SR_GameServer.exe sections to their addresses (image base 0x480000) inside a big
// zeroed array of this exe (linked at 0x400000), loads sighttest\dbghelp.dll with regions=-32733,0x8030, then RUNS each
// patched check: the bytes after the replaced cmp (the original jnz) are overwritten in this copy with `setz al / ret`
// (setter: `setz al / pop esi / ret`), so calling the site returns 1 when the check says "like 0x8001".
// Expected: 0x8001, 0x8023 (-32733) and 0x8030 match; 0x8000, 0x8022, 0x8024 and 0x0123 do not.
#include <windows.h>
#include <stdio.h>
#include <string.h>

static BYTE g_image[0xE00000];
static BYTE g_obj[0x200];
static DWORD g_target; static WORD g_val; static DWORD g_res;

static void CallEcx() { __asm { pushad
    lea ecx, g_obj
    mov eax, g_target
    call eax
    movzx eax, al
    mov g_res, eax
    popad } }
static void CallEsi() { __asm { pushad
    lea esi, g_obj
    mov eax, g_target
    call eax
    movzx eax, al
    mov g_res, eax
    popad } }
static void CallEdi() { __asm { pushad
    lea edi, g_obj
    mov eax, g_target
    call eax
    movzx eax, al
    mov g_res, eax
    popad } }
static void CallAx()  { __asm { pushad
    mov ax, g_val
    mov ebx, g_target
    call ebx
    movzx eax, al
    mov g_res, eax
    popad } }

struct T { DWORD at; int len; int field; void (*call)(); bool setter; const char* what; };
static const T kT[] = {
    { 0xC5B900, 6, 0x78, CallEcx, false, "block count      [ecx+0x78]" },
    { 0xC5E216, 6, 0x78, CallEsi, false, "block centre     [esi+0x78]" },
    { 0xC5F606, 9, 0x8C, CallEdi, false, "position->block  [edi+0x8C]" },
    { 0xC60869, 6, 0x78, CallEdi, false, "neighbours       [edi+0x78]" },
    { 0xC5F3F8, 5, -1,   CallAx,  true,  "region setter    ax" },
};

int main()
{
    DWORD lo = (DWORD)g_image, hi = lo + sizeof(g_image);
    FILE* f = nullptr; fopen_s(&f, "C:\\Users\\Administrator\\Desktop\\Joymax_Bins\\GameServer\\GS1\\SR_GameServer.exe", "rb");
    if (!f) { printf("cannot open SR_GameServer.exe\n"); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    BYTE* file = (BYTE*)malloc(n); fread(file, 1, n, f); fclose(f);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(file + ((IMAGE_DOS_HEADER*)file)->e_lfanew);
    DWORD base = nt->OptionalHeader.ImageBase;
    IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        DWORD va = base + s[i].VirtualAddress, len = min(s[i].SizeOfRawData, s[i].Misc.VirtualSize);
        if (va < lo || va + max(s[i].Misc.VirtualSize, len) > hi) { printf("section outside the array\n"); return 1; }
        memcpy((void*)va, file + s[i].PointerToRawData, len);
    }
    DWORD old; VirtualProtect(g_image, sizeof(g_image), PAGE_EXECUTE_READWRITE, &old);

    CreateDirectoryA("sighttest", nullptr);
    CopyFileA("..\\bin\\dbghelp.dll", "sighttest\\dbghelp.dll", FALSE);
    DeleteFileA("sighttest\\GS_silk.log");
    FILE* ini = nullptr; fopen_s(&ini, "sighttest\\dbghelp.ini", "w");
    fprintf(ini, "[silk]\nenabled=0\n[sql]\nconn=DRIVER={ODBC Driver 17 for SQL Server};SERVER=127.0.0.1,1;UID=x;PWD=x;\n"
                 "[unique]\nhide_notice=0\n[dungeon_sight]\nregions=-32733, 0x8030\ncell=640\n");
    fclose(ini);
    if (!LoadLibraryA("sighttest\\dbghelp.dll")) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }

    int fails = 0;
    static const WORD vals[] = { 0x8001, 0x8023, 0x8030, 0x8000, 0x8022, 0x8024, 0x0123 };
    for (const T& t : kT) {
        BYTE* p = (BYTE*)t.at;
        printf("%-30s site %02X", t.what, p[0]);
        if (p[0] != 0xE9) { printf("  NOT PATCHED\n"); fails++; continue; }
        BYTE* after = p + t.len;                       // first byte after the replaced instructions
        if (t.setter) { BYTE r[] = { 0x0F, 0x94, 0xC0, 0x5E, 0xC3 }; memcpy(after, r, sizeof(r)); }
        else          { BYTE r[] = { 0x0F, 0x94, 0xC0, 0xC3 };       memcpy(after, r, sizeof(r)); }
        for (WORD v : vals) {
            memset(g_obj, 0, sizeof(g_obj));
            if (t.field >= 0) *(WORD*)(g_obj + t.field) = v;
            g_val = v; g_target = t.at; g_res = 99; t.call();
            bool want = v == 0x8001 || v == 0x8023 || v == 0x8030;
            printf("  %04X:%lu", v, g_res);
            if ((g_res == 1) != want) { printf("(WRONG)"); fails++; }
        }
        printf("\n");
    }
    // cell=640: the 5 grid loads read 640.0 (not the shared 320.0), -640 and 320 in the grid-only constants
    static const DWORD loads[] = { 0xC5E290, 0xC5F653, 0xC62859, 0xC62A06, 0xC62A40 };
    for (DWORD a : loads) {
        const BYTE* p = (const BYTE*)a; DWORD to = *(const DWORD*)(p + 2);
        bool ok = p[0] == 0xDD && p[1] == 0x05 && to != 0xDC1230 && *(const double*)to == 640.0;
        printf("cell load 0x%08lX -> 0x%08lX = %g %s\n", a, to, *(const double*)to, ok ? "ok" : "WRONG"); fails += !ok;
    }
    bool c = *(const double*)0xDC1230 == 320.0 && *(const double*)0xE3B378 == -640.0 && *(const double*)0xE3B1B0 == 320.0;
    printf("shared 320.0 kept, -cell = %g, half = %g %s\n", *(const double*)0xE3B378, *(const double*)0xE3B1B0, c ? "ok" : "WRONG"); fails += !c;
    printf("%s\n", fails ? "FAILED" : "ALL OK");
    return fails;
}
