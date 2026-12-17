// DungeonSight add-on test (arg "chain": also loads the live GsSilk v4 as dbghelp_gssilk.dll; arg "default": no ini). Based on the v5.7 sight test: copies the real SR_GameServer.exe sections to their addresses (image base 0x480000) inside a big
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

int main(int argc, char** argv)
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

    bool chain = argc > 1 && !strcmp(argv[1], "chain"), def = argc > 1 && !strcmp(argv[1], "default");
    const char* dir = chain ? "t_chain" : def ? "t_default" : "t_alone";
    char p[MAX_PATH];
    CreateDirectoryA(dir, nullptr);
    _snprintf_s(p, _TRUNCATE, "%s\\dbghelp.dll", dir); CopyFileA("..\\bin\\dbghelp.dll", p, FALSE);
    _snprintf_s(p, _TRUNCATE, "%s\\DungeonSight.log", dir); DeleteFileA(p);
    _snprintf_s(p, _TRUNCATE, "%s\\GS_silk.log", dir); DeleteFileA(p);
    _snprintf_s(p, _TRUNCATE, "%s\\DungeonSight.ini", dir); DeleteFileA(p);   // old v1 ini: must be ignored
    _snprintf_s(p, _TRUNCATE, "%s\\GS_silk.ini", dir);
    if (def) DeleteFileA(p);
    else { FILE* ini = nullptr; fopen_s(&ini, p, "w"); fprintf(ini, "[dungeon_sight]\nregions=-32733, 0x8030\n"); fclose(ini); }
    if (chain) {
        _snprintf_s(p, _TRUNCATE, "%s\\dbghelp_gssilk.dll", dir);
        CopyFileA("C:\\Users\\Administrator\\Desktop\\Joymax_Bins\\GameServer\\GS1\\dbghelp.dll", p, FALSE);
        _snprintf_s(p, _TRUNCATE, "%s\\GS_silk.ini", dir);
        FILE* ini = nullptr; fopen_s(&ini, p, "a");   // same file: GsSilk keys after [dungeon_sight]
        fprintf(ini, "[silk]\nenabled=0\n[sql]\nconn=DRIVER={ODBC Driver 17 for SQL Server};SERVER=127.0.0.1,1;UID=x;PWD=x;\n");
        fclose(ini);
    }
    _snprintf_s(p, _TRUNCATE, "%s\\dbghelp.dll", dir);
    if (!LoadLibraryA(p)) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }
    printf("mode %s\n", dir);
    if (chain) {
        printf("dbghelp_gssilk.dll loaded: %s\n", GetModuleHandleA("dbghelp_gssilk.dll") ? "yes" : "NO");
    }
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
            bool want = v == 0x8001 || v == 0x8023 || (v == 0x8030 && !def);
            printf("  %04X:%lu", v, g_res);
            if ((g_res == 1) != want) { printf("(WRONG)"); fails++; }
        }
        printf("\n");
    }
    if (chain && !GetModuleHandleA("dbghelp_gssilk.dll")) fails++;
    printf("%s\n", fails ? "FAILED" : "ALL OK");
    return fails;
}
