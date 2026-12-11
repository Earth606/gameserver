// Fake SR_GameServer layout in a test process: price-check head at 0x75C360, player vtable 0xDD5ADC.
// Loads hooktest\dbghelp.dll (with hooktest\GS_silk.ini) and times calls through the hook.
// SQL in the test ini points at a closed port, so this checks: no stall when SQL is dead,
// non-device-4 items skipped, live ini reload, enabled=0.
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef unsigned short (__stdcall *PriceCheck)(void* player, void* a2, void* item, DWORD* info);

// conn = the live GS2 ini's conn (read here, never printed), or a closed port when realSql is false.
static bool g_realSql = false;
static void WriteIni(const char* path, int enabled, int each)
{
    char conn[1024] = "DRIVER={ODBC Driver 17 for SQL Server};SERVER=127.0.0.1,1;UID=x;PWD=x;";
    if (g_realSql)
        GetPrivateProfileStringA("sql", "conn", conn, conn, sizeof(conn),
            "C:\\Users\\Administrator\\Desktop\\Joymax_Bins\\GameServer\\GS2\\GS_silk.ini");
    FILE* f = nullptr; fopen_s(&f, path, "w");
    fprintf(f, "[silk]\nenabled=%d\n[sql]\nconn=%s\n[log]\neach=%d\n", enabled, conn, each);
    fclose(f);
}

static double Call(PriceCheck pc, BYTE* player, DWORD device, BYTE* item)
{
    DWORD info[64] = { 0 };   // the real caller zeroes it; the fake check fills it from a2 like 0x75C200 does
    LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    unsigned short r = pc(player, (void*)(DWORD_PTR)device, item, info);
    QueryPerformanceCounter(&b);
    if (r != 1) printf("  (price check returned %u, expected 1)\n", r);
    return (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart;
}

// Fake packet functions, recording what the DLL sends.
static DWORD g_opcode, g_sent, g_payload, g_payloadLen;
static BYTE  g_msg[16];
struct FakeObj {
    void* __thiscall NewMsg(DWORD op) { g_opcode = op; return g_msg; }
    void  __thiscall Send(void* m) { if (m == g_msg) ++g_sent; }
    void  __thiscall Write(const void* p, int n) { if (n == 4) g_payload = *(const DWORD*)p; g_payloadLen += n; }
};
static void* MemberPtr(void* (__thiscall FakeObj::*f)(DWORD)) { return *(void**)&f; }
static void* MemberPtr(void (__thiscall FakeObj::*f)(void*)) { return *(void**)&f; }
static void* MemberPtr(void (__thiscall FakeObj::*f)(const void*, int)) { return *(void**)&f; }
static void* const FakeNewMsgP = MemberPtr(&FakeObj::NewMsg);
static void* const FakeSendP   = MemberPtr(&FakeObj::Send);
static void* const FakeWriteP  = MemberPtr(&FakeObj::Write);
#define FakeNewMsg (*(BYTE*)FakeNewMsgP)
#define FakeSend   (*(BYTE*)FakeSendP)
#define FakeWrite  (*(BYTE*)FakeWriteP)

static double CallMall(BYTE* player)
{
    LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    DWORD r;
    __asm {
        push 0              // the 0x7121 message (unused by the fake)
        mov ecx, player
        mov eax, 0x00614DE0
        call eax
        mov r, eax
    }
    QueryPerformanceCounter(&b);
    if (r != 0) printf("  (0x7121 handler returned %lu, expected 0)\n", r);
    return (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart;
}

int main()
{
    // The exe is linked at 0x400000; this big zeroed array covers 0x75C360 and 0xDD5ADC like the real image.
    static BYTE fake[0xA00000];
    if ((DWORD)fake > 0x0075C000 || (DWORD)fake + sizeof(fake) < 0x00DD6000) { printf("fake image misplaced %p\n", fake); return 1; }
    DWORD old; VirtualProtect((void*)0x0075C000, 0x1000, PAGE_EXECUTE_READWRITE, &old);
    BYTE* fn = (BYTE*)0x0075C360;
    const BYTE body[] = { 0x8B,0x44,0x24,0x0C, 0x0F,0xB7,0x50,0x06,   // the real first 8 bytes
                          0x56, 0x57,                                 // push esi / push edi
                          0x8B,0x74,0x24,0x18,                        // mov esi,[esp+18]  info
                          0x8B,0x7C,0x24,0x0C,                        // mov edi,[esp+0C]  player
                          0x8B,0x4C,0x24,0x10,                        // mov ecx,[esp+10]  a2 = device bits
                          0x89,0x0E,                                  // mov [esi],ecx     (like 0x75C200)
                          0xB8,0x01,0x00,0x00,0x00,                   // mov eax,1
                          0xE9,0,0,0,0 };                             // jmp 0x75C384
    memcpy(fn, body, sizeof(body));
    *(DWORD*)(fn + sizeof(body) - 4) = 0x0075C384 - (0x0075C360 + sizeof(body));
    const BYTE at384[] = { 0x0F,0xB7,0xC0, 0x66,0x3D,0x01,0x00, 0x74,0x0E,   // real bytes at 0x75C384
                           0x31,0xC0, 0x5F, 0x5E, 0xC2,0x10,0x00 };          // 0x75C38D: fail path
    memcpy((void*)0x0075C384, at384, sizeof(at384));
    const BYTE at39b[] = { 0x66,0xB8,0x01,0x00, 0x5F, 0x5E, 0xC2,0x10,0x00 }; // 0x75C39B: ok path, ax=1
    memcpy((void*)0x0075C39B, at39b, sizeof(at39b));
    *(DWORD*)(0x00DD5ADC - 4) = 0x12345678;                          // "RTTI" slot is non-zero

    // Fake 0x7121 handler at 0x614DE0: the real first 6 bytes, then xor eax,eax / pop esi / pop ebx / ret 4.
    VirtualProtect((void*)0x00614000, 0x1000, PAGE_EXECUTE_READWRITE, &old);
    const BYTE mallReq[] = { 0x53, 0x56, 0x8B,0x74,0x24,0x0C, 0x31,0xC0, 0x5E, 0x5B, 0xC2,0x04,0x00 };
    memcpy((void*)0x00614DE0, mallReq, sizeof(mallReq));
    // Fake player packet functions (vtable 0xDD5ADC +0x288 / +0x28C) and the message write at 0x483390.
    *(void**)(0x00DD5ADC + 0x288) = (void*)&FakeNewMsg;
    *(void**)(0x00DD5ADC + 0x28C) = (void*)&FakeSend;
    VirtualProtect((void*)0x00483000, 0x1000, PAGE_EXECUTE_READWRITE, &old);
    *(BYTE*)0x00483390 = 0xE9;
    *(DWORD*)0x00483391 = (DWORD)&FakeWrite - (0x00483390 + 5);

    static BYTE player[0x2900] = {0}, inst[0x100] = {0}, item[0x40] = {0};
    *(DWORD*)player = 0x00DD5ADC;
    *(BYTE**)(player + 0x34) = inst;
    *(int*)(inst + 0x20) = 1;
    *(int*)(player + 0x24BC) = 777;

    g_realSql = __argc > 1 && strcmp(__argv[1], "realsql") == 0;
    WriteIni("hooktest\\GS_silk.ini", 1, 1);
    DeleteFileA("hooktest\\GS_silk.log");
    HMODULE h = LoadLibraryA("hooktest\\dbghelp.dll");
    if (!h) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }
    printf("hook at 0x75C384: %s, 0x75C360 untouched: %s, mall hook at 0x614DE0: %s\n",
           *(BYTE*)0x0075C384 == 0xE9 ? "yes" : "NO", fn[0] == 0x8B ? "yes" : "NO", *(BYTE*)0x00614DE0 == 0xE9 ? "yes" : "NO");
    PriceCheck pc = (PriceCheck)fn;

    if (g_realSql) {
        // Real SK_Silk read for CharID 1 through both hooks.
        double t1 = Call(pc, player, 4, item);
        printf("device 4, real SQL, 1st (connect): %.3f ms, gift field now %d\n", t1, *(int*)(player + 0x24BC));
        printf("device 4, real SQL, again: %.3f ms\n", Call(pc, player, 4, item));
        double t2 = CallMall(player);
        printf("Item Mall open: %.3f ms -> sent opcode %04lX x%lu, %lu bytes, value %lu\n",
               t2, g_opcode, g_sent, g_payloadLen, g_payload);
        WriteIni("hooktest\\GS_silk.ini", 1, 1);
        WritePrivateProfileStringA("silk", "mall", "0", "hooktest\\GS_silk.ini");
        Sleep(7000);
        g_sent = 0;
        double t3 = CallMall(player);
        printf("Item Mall open with mall=0: %.3f ms -> sent x%lu\n", t3, g_sent);
        Sleep(1500);
        return 0;
    }
    printf("Item Mall open, SQL dead: %.3f ms -> sent x%lu (expected 0)\n", CallMall(player), g_sent);

    printf("device 2 (own silk) : %.3f ms\n", Call(pc, player, 2, item));
    printf("device 1 (gold)     : %.3f ms\n", Call(pc, player, 1, item));
    printf("device 4, SQL dead, 1st: %.3f ms (cap 250)\n", Call(pc, player, 4, item));
    Sleep(4000);
    printf("device 4, SQL known down: %.3f ms\n", Call(pc, player, 4, item));
    printf("gift field still 777: %s\n", *(int*)(player + 0x24BC) == 777 ? "yes" : "NO");

    WriteIni("hooktest\\GS_silk.ini", 0, 1);
    Sleep(7000);
    printf("device 4, enabled=0: %.3f ms\n", Call(pc, player, 4, item));
    WriteIni("hooktest\\GS_silk.ini", 1, 0);
    Sleep(7000);
    printf("device 4, enabled=1 again: %.3f ms\n", Call(pc, player, 4, item));
    Sleep(1500);
    return 0;
}
