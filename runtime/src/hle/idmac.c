/* iDmacDrv32.dll: the driver of the I/O board on NESiCAxLive Type X2 cabinets (Goketsuji
 * Ichizoku Matsuri Senzo Kuyou). The game opens it by ordinal and polls 32-bit registers:
 *   0x0400            read once at open
 *   0x4000 / 0x4004   status words (bits 16-23 >= 3: the game acknowledges by writing 0)
 *   0x4120-0x412c, 0x41a0-0x41ac   input words; 0x4100-0x410c, 0x4180-0x418c   outputs
 *   0x4140 / 0x4144, 0x41c0 / 0x41c4   coin counters (the game writes minus what it took)
 * Every call returns a Win32 error code (0 = success) and writes a status through its last
 * argument. */
#include <stdlib.h>
#include <string.h>

#include "../core.h"
#include "../jvs.h"
#include "x2/recomp.h"

static u32 regs[0x4400 / 4]; /* 0x0000-0x43ff, word-indexed */
static bool trace = false;

static bool yata_one_board(void) { return x2_game && x2_game->id && !strcmp(x2_game->id, "yatagarasu"); }

static u32 *reg(u32 r) { return r < sizeof regs && !(r & 3) ? &regs[r / 4] : NULL; }

/* a node's input word from the JVS state. Each node is one player's panel (Goketsuji reads player
   2 from node 2): JVS switch bits 15 (start) .. 2 (button 8) at these bit positions (a second
   player on the same node would be one bit higher; unused); the test switch at bit 6, node 1 */
static u32 input_word(int node) {
    static const u8 pos[14] = {4, 2, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30};
    u8 sys;
    u16 p[2];
    jvs_get_switches(&sys, &p[0], &p[1]);
    u32 w = node == 0 && sys & JVS_SYS_TEST ? 0x40u : 0;
    for (int k = 0; k < 14; k++)
        if (p[node] & (1u << (15 - k))) w |= 1u << pos[k];
    /* Yatagarasu: one board, its node carrying both players (player 2 one bit higher) */
    if (node == 0 && yata_one_board())
        for (int k = 0; k < 14; k++)
            if (p[1] & (1u << (15 - k))) w |= 1u << (pos[k] + 1);
    return w;
}
/* (index, &handle, &status) */
static void Open(X2Cpu *c) {
    if (ARG(1)) WR32(ARG(1), 1);
    if (ARG(2)) WR32(ARG(2), 0);
    trace = getenv("X2_TRACE") != NULL;
    /* both nodes linked (bytes 0 and 2 set; byte 2 >= 3 flags the status as new, and the game
       writes 0 back once it has taken it) */
    *reg(0x4000) = 0x00030001;
    /* Yatagarasu has one board (both players on node 1): a second linked node makes its count
       differ from the boards it enumerated, and it closes itself to run the test mode */
    *reg(0x4004) = yata_one_board() ? 0 : 0x00030001;
    x2_log("idmac: board %u opened", ARG(0));
    RET(0);
}
/* (handle, &status) */
static void Close(X2Cpu *c) {
    if (ARG(1)) WR32(ARG(1), 0);
    RET(0);
}
/* (handle, register, &value, &status) */
static void RegisterRead(X2Cpu *c) {
    u32 r = ARG(1), *p = reg(r), v = p ? *p : 0;
    if (r == 0x4120 || r == 0x41a0) v = input_word(r == 0x41a0);
    else if (r == 0x4140 || r == 0x41c0) v = jvs_get_coins(r == 0x41c0); /* each node's first coin slot */
    if (trace) x2_log("idmac: read %04x -> %08x", r, v);
    if (ARG(2)) WR32(ARG(2), v);
    if (ARG(3)) WR32(ARG(3), 0);
    RET(p ? 0 : 87); /* ERROR_INVALID_PARAMETER */
}
/* (handle, register, value, &status) */
static void RegisterWrite(X2Cpu *c) {
    u32 r = ARG(1), *p = reg(r);
    if (trace) x2_log("idmac: write %04x <- %08x", r, ARG(2));
    if (r == 0x4140 || r == 0x41c0) jvs_add_coins(r == 0x41c0, (s32)ARG(2)); /* minus the coins taken */
    else if (p) *p = ARG(2);
    if (ARG(3)) WR32(ARG(3), 0);
    RET(p ? 0 : 87);
}
/* cdecl: the callers pop the arguments (`add esp` after each call in both games) */
const X2Hle x2_hle_idmac[] = {
    {"#1", Open, -1}, {"#2", Close, -1}, {"#5", RegisterRead, -1}, {"#6", RegisterWrite, -1}, {NULL, NULL, 0},
};

/* ---- NxL2Core.dll: the NESiCAxLive2 system library (Million Arthur Arcana Blood) ------------
 * The cabinet's services with no server and no card reader: inputs and coins come from the same
 * JVS state as the I/O boards, every setting keeps the caller's default. All cdecl. */
static void nx_zero(X2Cpu *c) { RET(0); }
static void nx_one(X2Cpu *c) { RET(1); }
static void nx_setting(X2Cpu *c) { RET(ARG(1)); } /* (key, default) */
/* one word for the panel: 0 test, 1 service, 2 start, 3-6 up down left right, 7-12 buttons 1-6 */
static void nx_input(X2Cpu *c) {
    u8 sys;
    u16 p[2];
    jvs_get_switches(&sys, &p[0], &p[1]);
    u32 w = sys & JVS_SYS_TEST ? 1u : 0;
    static const u8 bit[12] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4}; /* start service U D L R 1-6 */
    static const u8 to[12] = {2, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    for (int k = 0; k < 12; k++)
        if (p[0] & (1u << bit[k])) w |= 1u << to[k];
    RET(w);
}
static void nx_coins(X2Cpu *c) { RET(jvs_get_coins(0) & 0x3fff); }
static void nx_take_coins(X2Cpu *c) { jvs_add_coins(0, -(s32)ARG(0)); RET(0); }
const X2Hle x2_hle_nxl2[] = {
    {"NxL2Init", nx_one, -1}, {"NxL2Update", nx_zero, -1}, {"NxL2Delete", nx_zero, -1},
    {"NxL2GetInput", nx_input, -1}, {"NxL2GetIOStatus", nx_zero, -1}, {"NxL2GetCoinCount", nx_coins, -1},
    {"NxL2GetCoinStatus", nx_zero, -1}, {"NxL2DecreaseCoinCount", nx_take_coins, -1},
    {"NxL2GetSystemSettingA", nx_setting, -1}, {"NxL2GetSystemSettingW", nx_setting, -1},
    {"NxL2GetGameSettingW", nx_setting, -1}, {"NxL2GetGameID", nx_zero, -1}, {"NxL2GetAppicationStep", nx_zero, -1},
    {"NxL2GetAutoEndRemainderTime", nx_zero, -1}, {"NxL2CheckStoreOpenTime", nx_zero, -1}, {"NxL2EnableWdt", nx_zero, -1},
    {"NxL2LockAutoEnd", nx_zero, -1}, {"NxL2UnlockAutoEnd", nx_zero, -1}, {"NxL2NotifyCredit", nx_zero, -1},
    {"NxL2NotifyEndApplication", nx_zero, -1}, {"NxL2AddBookkeeping", nx_zero, -1}, {"NxL2RequestRFID", nx_zero, -1},
    {"NxL2CancelRequestRFID", nx_zero, -1}, {"NxL2IsRFIDRead", nx_zero, -1}, {"NxL2GetRFIDResult", nx_zero, -1},
    {"NxL2GetRFIDID", nx_zero, -1}, {NULL, NULL, 0},
};
