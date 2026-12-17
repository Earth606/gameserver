// Dungeon sight: listed dungeon regions use whole-dof-block sight like West_China (0x8001). Included by GsSilk.cpp.
//
// How the GameServer decides who sees whom in a dungeon (SR_GameServer.exe, image base 0x480000):
//   - The dungeon region (vtable 0xDDB1D4) makes one sight block (CMsgBlockObject, 0x60 bytes) per "block" of the
//     dungeon's CRTNavMeshDungeon. Players see objects in their own block and in that block's neighbours.
//   - Normally a block is a 320 x 320 cell of a grid the server builds over the dof bounding box
//     (loader 0xC621C0: nx = ceil(w / 320), ny = ceil(h / 3200000), nz = ceil(d / 320)).
//     Position -> cell is 0xC5F600 ((x - minX) / 320, (z - minZ) / 320); neighbours are the 3x3 cells around
//     (0xC60830). So in a dungeon you only see objects about 320-640 units away. In small walled rooms that never
//     shows; in an open arena a monster vanishes after one step (the server despawns it: the HP bar closes).
//   - Region 0x8001 (-32767, West_China / Donwhang cave) is hard-coded to skip that grid: the setter 0xC5F3F0
//     clears the grid, and four functions (block count 0xC5B900, block centre 0xC5E210, position -> block 0xC5F600,
//     neighbours 0xC60830) use whole dof blocks (each placed .bsr) and their links instead.
//
// This module makes those five 0x8001 checks also accept the regions listed in dbghelp.ini:
//     [dungeon_sight]
//     regions=-32733            ; comma list of dungeon region ids (signed or 0x8023). Empty = off.
// Default when the key is missing: -32733 (C9 Arena Stage, whose dof is one block = the whole arena in sight).
// Each check `cmp word [reg+off], 0x8001` (or `cmp ax, 0x8001` in the setter) becomes a jump to a small stub that
// compares with 0x8001 and then each listed region, and jumps back to the original jnz with ZF set if any matched.
// Installed from DllMain, before the server loads its dungeons. Every site is checked byte for byte first.
//
// Sight range of every OTHER dungeon (v5.9): the grid cell size, 320 by default:
//     [dungeon_sight]
//     cell=320                  ; 100..100000. A player sees the 3x3 cells around them, so about cell .. 2 x cell.
// The cell size is the double 320.0 at 0xDC1230, but that constant is shared with non-dungeon code (0x53C793,
// 0x63D855, ...), so it is NOT changed. Instead the 5 grid instructions that read it (fld qword [0xDC1230] at
// 0xC5E290 block centre, 0xC5F653 position -> cell, 0xC62859 / 0xC62A06 / 0xC62A40 grid build) are pointed at our own
// double, and the two constants only the grid uses are rewritten: -320.0 at 0xE3B378 (cell count, read once at
// 0xC626E5) and 160.0 at 0xE3B1B0 (half a cell for the cell centre, read once at 0xC5E29F). Height cells (3,200,000)
// stay. Regions in regions= don't use the grid at all (whole dof), so cell= doesn't change them.

#include <stdlib.h>   // strtol

struct SightSite {
    DWORD at;          // address of the cmp
    BYTE  len;         // bytes replaced by the jmp (cmp, plus push esi in the setter)
    BYTE  cmpLen;      // length of the cmp instruction (its last 2 bytes are the 0x8001 immediate)
    BYTE  orig[9];     // original bytes (cmp [+ push esi])
    BYTE  next[2];     // the jnz that follows the replaced bytes (not changed, only checked)
    BYTE  nextAt;      // offset of that jnz from `at`
    const char* what;
};

static const SightSite kSightSites[] = {
    { 0x00C5B900, 6, 6, { 0x66, 0x81, 0x79, 0x78, 0x01, 0x80 },             { 0x75, 0x06 }, 6,  "block count" },
    { 0x00C5E216, 6, 6, { 0x66, 0x81, 0x7E, 0x78, 0x01, 0x80 },             { 0x75, 0x2E }, 6,  "block centre" },
    { 0x00C5F606, 9, 9, { 0x66, 0x81, 0xBF, 0x8C, 0x00, 0x00, 0x00, 0x01, 0x80 }, { 0x75, 0x10 }, 9, "position -> block" },
    { 0x00C60869, 6, 6, { 0x66, 0x81, 0x7F, 0x78, 0x01, 0x80 },             { 0x75, 0x1E }, 6,  "neighbour blocks" },
    // setter: cmp ax,0x8001 / push esi / mov esi,ecx / mov [esi+0x8C],ax / jnz  (push and mov keep the flags)
    { 0x00C5F3F8, 5, 4, { 0x66, 0x3D, 0x01, 0x80, 0x56 },                    { 0x75, 0x54 }, 14, "region setter (clears the grid)" },
};
static const int kSightMax = 8;           // listed regions (keeps every je within rel8 range)

static int ParseSightRegions(const char* s, WORD* out)
{
    int n = 0;
    char buf[512]; strncpy_s(buf, s, _TRUNCATE);
    char* ctx = nullptr;
    for (char* t = strtok_s(buf, ", \t", &ctx); t && n < kSightMax; t = strtok_s(nullptr, ", \t", &ctx)) {
        char* end = nullptr;
        long v = strtol(t, &end, 0);
        if (end == t) { Log("Dungeon sight: ignored '%s' (not a number)", t); continue; }
        WORD w = (WORD)(v & 0xFFFF);
        if (!(w & 0x8000) || w == 0x8001) { Log("Dungeon sight: ignored %ld (not a dungeon region, or 0x8001 itself)", v); continue; }
        bool dup = false;
        for (int i = 0; i < n; i++) dup |= out[i] == w;
        if (!dup) out[n++] = w;
    }
    return n;
}

static bool SightCheck()
{
    for (const SightSite& s : kSightSites) {
        const BYTE* p = (const BYTE*)s.at;
        if (memcmp(p, s.orig, s.len) != 0 || memcmp(p + s.nextAt, s.next, 2) != 0) {
            Log("Dungeon sight NOT installed: unexpected bytes at 0x%08X (%s)", s.at, s.what);
            return false;
        }
    }
    return true;
}

// Stub: [cmp X,0x8001 / je done] [cmp X,r1 / je done] ... cmp X,rN / done: [push esi] / jmp back
static BYTE* SightBuildStub(BYTE* o, const SightSite& s, const WORD* regs, int n)
{
    WORD vals[kSightMax + 1]; vals[0] = 0x8001;
    for (int i = 0; i < n; i++) vals[i + 1] = regs[i];
    int count = n + 1;
    BYTE* jes[kSightMax + 1]; int nj = 0;
    for (int i = 0; i < count; i++) {
        memcpy(o, s.orig, s.cmpLen);
        o[s.cmpLen - 2] = (BYTE)(vals[i] & 0xFF);
        o[s.cmpLen - 1] = (BYTE)(vals[i] >> 8);
        o += s.cmpLen;
        if (i + 1 < count) { o[0] = 0x74; o[1] = 0; jes[nj++] = o; o += 2; }   // je done (patched below)
    }
    BYTE* done = o;
    for (int i = 0; i < nj; i++) jes[i][1] = (BYTE)(done - (jes[i] + 2));
    if (s.len > s.cmpLen) { memcpy(o, s.orig + s.cmpLen, s.len - s.cmpLen); o += s.len - s.cmpLen; }  // push esi
    o[0] = 0xE9; *(DWORD*)(o + 1) = (s.at + s.len) - (DWORD)(o + 5); o += 5;                       // jmp back
    return o;
}

static const DWORD kCellConst  = 0x00DC1230;     // 320.0 (shared)
static const DWORD kCellNeg    = 0x00E3B378;     // -320.0 (cell count only)
static const DWORD kCellHalf   = 0x00E3B1B0;     // 160.0  (cell centre only)
static const DWORD kCellLoads[5] = { 0x00C5E290, 0x00C5F653, 0x00C62859, 0x00C62A06, 0x00C62A40 };   // fld qword [kCellConst]
static double g_cell = 320.0;                    // our cell size (the 5 loads point here when cell != 320)

static bool PatchBytes(DWORD at, const void* src, size_t n)
{
    DWORD old;
    if (!VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void*)at, src, n);
    VirtualProtect((void*)at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
    return true;
}

static void InstallSightCell()
{
    int cell = (int)GetPrivateProfileIntA("dungeon_sight", "cell", 320, g_ini);
    if (cell == 320) { Log("Dungeon sight range: original (cell=320: about 320-640 units in dungeons)"); return; }
    if (cell < 100 || cell > 100000) { Log("Dungeon sight range: ignored cell=%d (allowed 100..100000), stays 320", cell); return; }
    for (DWORD a : kCellLoads) {
        const BYTE* p = (const BYTE*)a;
        if (p[0] != 0xDD || p[1] != 0x05 || *(const DWORD*)(p + 2) != kCellConst) {
            Log("Dungeon sight range NOT changed: unexpected bytes at 0x%08X", a); return;
        }
    }
    if (*(const double*)kCellConst != 320.0 || *(const double*)kCellNeg != -320.0 || *(const double*)kCellHalf != 160.0) {
        Log("Dungeon sight range NOT changed: unexpected constants"); return;
    }
    g_cell = (double)cell;
    double neg = -g_cell, half = g_cell / 2.0;
    if (!PatchBytes(kCellNeg, &neg, 8) || !PatchBytes(kCellHalf, &half, 8)) { Log("Dungeon sight range: VirtualProtect failed"); return; }
    DWORD to = (DWORD)&g_cell;
    for (DWORD a : kCellLoads) PatchBytes(a + 2, &to, 4);
    Log("Dungeon sight range: cell=%d (dungeons see about %d-%d units; 5 loads + 2 constants patched)", cell, cell, cell * 2);
}

static void InstallDungeonSight()
{
    InstallSightCell();                          // independent of regions=

    char raw[512];
    GetPrivateProfileStringA("dungeon_sight", "regions", "-32733", raw, sizeof(raw), g_ini);
    WORD regs[kSightMax];
    int n = ParseSightRegions(raw, regs);
    if (n == 0) { Log("Dungeon sight: off (no regions in [dungeon_sight] regions=)"); return; }
    if (!SightCheck()) return;

    const int nSites = (int)(sizeof(kSightSites) / sizeof(kSightSites[0]));
    BYTE* mem = (BYTE*)VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!mem) { Log("Dungeon sight NOT installed: VirtualAlloc failed"); return; }
    BYTE* stubs[8]; BYTE* o = mem;
    for (int i = 0; i < nSites; i++) { stubs[i] = o; o = SightBuildStub(o, kSightSites[i], regs, n); }
    FlushInstructionCache(GetCurrentProcess(), mem, o - mem);

    for (int i = 0; i < nSites; i++) {
        const SightSite& s = kSightSites[i];
        BYTE* p = (BYTE*)s.at; DWORD old;
        if (!VirtualProtect(p, s.len, PAGE_EXECUTE_READWRITE, &old)) { Log("Dungeon sight: VirtualProtect failed at 0x%08X", s.at); return; }
        BYTE patch[16]; patch[0] = 0xE9; *(DWORD*)(patch + 1) = (DWORD)stubs[i] - (s.at + 5);
        for (int k = 5; k < s.len; k++) patch[k] = 0x90;
        memcpy(p, patch, s.len);
        VirtualProtect(p, s.len, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, s.len);
    }
    char list[160] = ""; size_t at = 0;
    for (int i = 0; i < n; i++) at += _snprintf_s(list + at, sizeof(list) - at, _TRUNCATE, "%s%d (0x%04X)", i ? ", " : "", (int)(short)regs[i], regs[i]);
    Log("Dungeon sight: regions %s see whole dof blocks like 0x8001 (5 checks patched)", list);
}
