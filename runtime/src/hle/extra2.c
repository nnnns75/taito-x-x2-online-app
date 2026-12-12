/* Imports added for Yatagarasu (MFC), En-Eins Perfektewelt, Raiden III / IV and Akai Katana Shin
 * (NESiCAxLive, 2011-2013): what an MFC application asks of the desktop at start (system colours,
 * focus, menus, dialogs, clipboard, hooks) answered as a cabinet would, with no desktop: no
 * menu, no clipboard, no dialog, no printer, no network. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../com.h"

static void ret0(X2Cpu *c) { RET(0); }
static void ret1(X2Cpu *c) { RET(1); }
static void retm1(X2Cpu *c) { RET(0xffffffffu); }
static void ret_arg0(X2Cpu *c) { RET(ARG(0)); }
static void ret_sfalse(X2Cpu *c) { RET(1); } /* S_FALSE */

/* ---- user32 ------------------------------------------------------------------------- */
static void GetSysColor(X2Cpu *c) {
    static const u32 col[31] = {0xc8d0d4, 0x6b2408, 0x6a240a, 0x808080, 0xc8d0d4, 0xffffff, 0x000000, 0x000000,
                                0x000000, 0xffffff, 0xc8d0d4, 0xc8d0d4, 0x808080, 0x6a240a, 0xffffff, 0xc8d0d4,
                                0x808080, 0x808080, 0x000000, 0xc8d0d4, 0xffffff, 0x404040, 0xc8d0d4, 0x000000,
                                0xe1ffff, 0xb5b5b5, 0x800000, 0xf0caa6, 0xc0c0c0, 0xff9933, 0xf0f0f0};
    RET(ARG(0) < 31 ? col[ARG(0)] : 0);
}
static void GetSysColorBrush(X2Cpu *c) { RET(0x1000 + ARG(0)); } /* a stock-like handle per colour */
static void PtInRect(X2Cpu *c) { /* (rect, POINT by value: x, y) */
    s32 x = (s32)ARG(1), y = (s32)ARG(2), *r = (s32 *)X2P(ARG(0));
    RET(x >= r[0] && x < r[2] && y >= r[1] && y < r[3]);
}
static void OffsetRect(X2Cpu *c) {
    if (!ARG(0)) { RET(0); return; }
    s32 *r = (s32 *)X2P(ARG(0));
    r[0] += (s32)ARG(1), r[2] += (s32)ARG(1), r[1] += (s32)ARG(2), r[3] += (s32)ARG(2);
    RET(1);
}
static void IsRectEmpty(X2Cpu *c) {
    s32 *r = (s32 *)X2P(ARG(0));
    RET(!ARG(0) || r[2] <= r[0] || r[3] <= r[1]);
}
static void IntersectRect(X2Cpu *c) {
    s32 *d = (s32 *)X2P(ARG(0)), *a = (s32 *)X2P(ARG(1)), *b = (s32 *)X2P(ARG(2));
    s32 l = a[0] > b[0] ? a[0] : b[0], t = a[1] > b[1] ? a[1] : b[1];
    s32 r = a[2] < b[2] ? a[2] : b[2], bo = a[3] < b[3] ? a[3] : b[3];
    if (l >= r || t >= bo) { memset(d, 0, 16); RET(0); return; }
    d[0] = l, d[1] = t, d[2] = r, d[3] = bo;
    RET(1);
}
static void EqualRect(X2Cpu *c) { RET(ARG(0) && ARG(1) && !memcmp(X2P(ARG(0)), X2P(ARG(1)), 16)); }
static void CopyRect(X2Cpu *c) {
    if (!ARG(0) || !ARG(1)) { RET(0); return; }
    memmove(X2P(ARG(0)), X2P(ARG(1)), 16);
    RET(1);
}
static void LoadStringA(X2Cpu *c) { /* (inst, id, buf, max): no string table: empty */
    if (ARG(2) && ARG(3)) WR8(ARG(2), 0);
    RET(0);
}
static void CharNextA(X2Cpu *c) {
    u32 p = ARG(0);
    if (!RD8(p)) { RET(p); return; }
    u8 b = RD8(p);
    RET(p + (((b >= 0x81 && b <= 0x9f) || (b >= 0xe0 && b <= 0xfc)) && RD8(p + 1) ? 2 : 1)); /* Shift-JIS */
}
static void GetDlgItemTextA(X2Cpu *c) {
    if (ARG(2) && ARG(3)) WR8(ARG(2), 0);
    RET(0);
}
static void GetMenuCheckMarkDimensions(X2Cpu *c) { RET(0x000d000d); }
static void RegisterClipboardFormatA(X2Cpu *c) {
    static u32 next = 0xc000;
    RET(next++);
}
static void SetWindowsHookExA(X2Cpu *c) { RET(0x7000 + ARG(0)); }

/* ---- shlwapi ------------------------------------------------------------------------ */
static void PathFindFileNameA(X2Cpu *c) {
    u32 p = ARG(0), r = p;
    for (u32 i = 0; RD8(p + i); i++)
        if ((RD8(p + i) == '\\' || RD8(p + i) == '/' || RD8(p + i) == ':') && RD8(p + i + 1)) r = p + i + 1;
    RET(r);
}
static void PathFindExtensionA(X2Cpu *c) {
    u32 p = ARG(0), dot = 0, i = 0;
    for (; RD8(p + i); i++) {
        u8 b = RD8(p + i);
        if (b == '.') dot = p + i;
        else if (b == '\\' || b == '/' || b == ' ') dot = 0;
    }
    RET(dot ? dot : p + i);
}
static void PathIsUNCA(X2Cpu *c) { RET(RD8(ARG(0)) == '\\' && RD8(ARG(0) + 1) == '\\'); }

/* ---- ws2_32 ------------------------------------------------------------------------- */
static void getaddrinfo(X2Cpu *c) {
    if (ARG(3)) WR32(ARG(3), 0);
    RET(11001); /* WSAHOST_NOT_FOUND: no network on the cabinet */
}

static void ws_gethostname(X2Cpu *c) { /* (name, len) */
    if (ARG(1) >= 8) memcpy(X2P(ARG(0)), "cabinet", 8);
    RET(ARG(1) >= 8 ? 0 : 0xffffffffu);
}
static void WSAStringToAddressA_none(X2Cpu *c) { RET(0xffffffffu); }
static void lstrcpynW(X2Cpu *c) { /* (dst, src, count) */
    u32 n = ARG(2), i = 0;
    for (; n && i + 1 < n && RD16(ARG(1) + 2 * i); i++) WR16(ARG(0) + 2 * i, RD16(ARG(1) + 2 * i));
    if (n) WR16(ARG(0) + 2 * i, 0);
    RET(ARG(0));
}

/* ---- advapi32: the registry is empty and read-only (as RegOpenKeyExA) ---------------- */
static void RegOpenKeyA(X2Cpu *c) {
    if (ARG(2)) WR32(ARG(2), 0);
    RET(2); /* ERROR_FILE_NOT_FOUND */
}
static void RegCreateKeyA(X2Cpu *c) {
    if (ARG(2)) WR32(ARG(2), 0);
    RET(5); /* ERROR_ACCESS_DENIED */
}
const X2Hle x2_hle_advapi32_extra2[] = {
    {"RegOpenKeyA", RegOpenKeyA, 3}, {"RegCreateKeyA", RegCreateKeyA, 3}, {"RegQueryValueA", RegOpenKeyA, 4},
    {"RegCreateKeyExA", RegCreateKeyA, 9}, {"RegDeleteKeyA", RegCreateKeyA, 2}, {"RegDeleteValueA", RegCreateKeyA, 2},
    {NULL, NULL, 0},
};
static void lstrcmpA(X2Cpu *c) {
    const char *a = ARG(0) ? (const char *)X2P(ARG(0)) : "", *b = ARG(1) ? (const char *)X2P(ARG(1)) : "";
    int r = strcmp(a, b);
    RET((u32)(r < 0 ? -1 : r > 0));
}
static void FileTimeToDosDateTime(X2Cpu *c) { /* (ft, *date, *time): 1 Jan 2012 00:00 */
    if (ARG(1)) WR16(ARG(1), (u16)((32 << 9) | (1 << 5) | 1));
    if (ARG(2)) WR16(ARG(2), 0);
    RET(1);
}
/* ---- Battle Fantasia, Rastan Saga, The Rumble Fish 2 ------------------------------------- */
static void WaitMessage_(X2Cpu *c) { usleep(1000); RET(1); }
static void GetUpdateRect(X2Cpu *c) { /* (hwnd, rect, erase): nothing to repaint */
    if (ARG(1)) memset(X2P(ARG(1)), 0, 16);
    RET(0);
}
static void GetLogicalDriveStringsA(X2Cpu *c) { /* (len, buf): C: and D: */
    static const char d[] = "C:\\\0D:\\\0";
    if (ARG(0) >= sizeof d && ARG(1)) { memcpy(X2P(ARG(1)), d, sizeof d); RET(sizeof d - 1); return; }
    RET(sizeof d);
}
static void mixer_none(X2Cpu *c) { RET(2); } /* MMSYSERR_BADDEVICEID: no mixer device */

const X2Hle x2_hle_winmm_extra2[] = {
    {"mixerGetNumDevs", ret0, 0}, {"mixerOpen", mixer_none, 5}, {"mixerClose", mixer_none, 1}, {"mixerGetDevCapsA", mixer_none, 3},
    {"mixerGetLineControlsA", mixer_none, 3}, {"mixerGetLineInfoA", mixer_none, 3}, {"mixerSetControlDetails", mixer_none, 3}, {NULL, NULL, 0},
};
const X2Hle x2_hle_k32_extra2[] = {
    {"GetLogicalDriveStringsA", GetLogicalDriveStringsA, 2}, {"lstrcpynW", lstrcpynW, 3},
    {"VirtualLock", ret1, 2}, {"VirtualUnlock", ret1, 2}, {"lstrcmpA", lstrcmpA, 2},
    {"SetFileTime", ret1, 4}, /* file dates are the host's */
    {"FileTimeToDosDateTime", FileTimeToDosDateTime, 3}, {NULL, NULL, 0},
};
const X2Hle x2_hle_user32_extra2[] = {
    {"FindWindowA", ret0, 2}, {"GetUpdateRect", GetUpdateRect, 3}, {"WaitMessage", WaitMessage_, 0},
    {"GetSysColor", GetSysColor, 1}, {"GetSysColorBrush", GetSysColorBrush, 1},
    {"SetFocus", ret0, 1}, {"GetFocus", ret0, 0}, {"SetCapture", ret0, 1}, {"ReleaseCapture", ret1, 0},
    {"GetCapture", ret0, 0}, {"SetActiveWindow", ret0, 1}, {"EnableWindow", ret0, 2}, {"IsWindowEnabled", ret1, 1},
    {"IsWindow", ret1, 1}, {"GetParent", ret0, 1}, {"GetWindow", ret0, 2}, {"GetTopWindow", ret0, 1},
    {"GetLastActivePopup", ret_arg0, 1}, {"GetKeyState", ret0, 1}, {"GetMessageTime", ret0, 0}, {"GetMessagePos", ret0, 0},
    {"PtInRect", PtInRect, 3}, {"OffsetRect", OffsetRect, 3}, {"IsRectEmpty", IsRectEmpty, 1},
    {"IntersectRect", IntersectRect, 3}, {"EqualRect", EqualRect, 2}, {"CopyRect", CopyRect, 2},
    {"MapWindowPoints", ret0, 4}, {"MoveWindow", ret1, 6}, {"SetParent", ret0, 2}, {"IsChild", ret0, 2},
    {"GetDlgItem", ret0, 2}, {"GetDlgCtrlID", ret0, 1}, {"SetWindowsHookExA", SetWindowsHookExA, 4},
    {"UnhookWindowsHookEx", ret1, 1}, {"CallNextHookEx", ret0, 4}, {"GetClassInfoA", ret0, 3},
    {"GetClassInfoExA", ret0, 3}, {"LoadStringA", LoadStringA, 4}, {"CharNextA", CharNextA, 1},
    {"DrawTextA", ret0, 5}, {"DrawTextExA", ret0, 6}, {"MessageBeep", ret1, 1}, {"WinHelpA", ret1, 4},
    {"GetSubMenu", ret0, 2}, {"GetMenuItemCount", retm1, 1}, {"GetMenuItemID", retm1, 2},
    {"GetMenuState", retm1, 3}, {"CheckMenuItem", retm1, 3}, {"DrawMenuBar", ret1, 1}, {"RemoveMenu", ret1, 3},
    {"ModifyMenuA", ret1, 5}, {"SetMenuItemBitmaps", ret1, 5},
    {"GetMenuCheckMarkDimensions", GetMenuCheckMarkDimensions, 0},
    {"RegisterClipboardFormatA", RegisterClipboardFormatA, 1}, {"OpenClipboard", ret0, 1},
    {"IsClipboardFormatAvailable", ret0, 1}, {"GetClipboardData", ret0, 1}, {"SetScrollInfo", ret0, 4},
    {"GetScrollInfo", ret0, 3}, {"InvalidateRgn", ret1, 3}, {"GrayStringA", ret1, 9}, {"TabbedTextOutA", ret0, 8},
    {"SetDlgItemTextA", ret1, 3}, {"SetDlgItemInt", ret1, 4}, {"GetDlgItemTextA", GetDlgItemTextA, 4},
    {"GetDlgItemInt", ret0, 4}, {"SendDlgItemMessageA", ret0, 5}, {"IsDlgButtonChecked", ret0, 2},
    {"IsDialogMessageA", ret0, 2}, {"CreateDialogParamA", ret0, 5}, {"CreateDialogIndirectParamA", ret0, 5},
    {"MapDialogRect", ret1, 2}, {"GetNextDlgTabItem", ret0, 3}, {"GetNextDlgGroupItem", ret0, 3},
    {"CopyAcceleratorTableA", ret0, 3}, {"LoadBitmapA", ret0, 2}, {"SetWindowContextHelpId", ret1, 2},
    {NULL, NULL, 0},
};
const X2Hle x2_hle_comctl32[] = {
    {"#17", ret0, 0} /* InitCommonControls */, {"InitCommonControls", ret0, 0}, {"InitCommonControlsEx", ret1, 1},
    {NULL, NULL, 0},
};
const X2Hle x2_hle_ole32_extra2[] = {
    {"OleInitialize", ret0, 1}, {"OleUninitialize", ret0, 0}, {"CoRevokeClassObject", ret0, 1},
    {"OleFlushClipboard", ret0, 0}, {"OleIsCurrentClipboard", ret_sfalse, 1}, {NULL, NULL, 0},
};
const X2Hle x2_hle_shlwapi_extra2[] = {
    {"PathFindFileNameA", PathFindFileNameA, 1}, {"PathFindExtensionA", PathFindExtensionA, 1},
    {"PathIsUNCA", PathIsUNCA, 1}, {"PathStripToRootA", ret1, 1}, {NULL, NULL, 0},
};
const X2Hle x2_hle_shell32_extra2[] = {
    {"SHGetSpecialFolderPathA", ret0, 4}, {"ShellExecuteA", ret0, 6}, {NULL, NULL, 0},
};
const X2Hle x2_hle_ws2_32_extra2[] = {
    {"#57", ws_gethostname, 2}, {"gethostname", ws_gethostname, 2}, {"WSAStringToAddressA", WSAStringToAddressA_none, 5},{"getaddrinfo", getaddrinfo, 4}, {"freeaddrinfo", ret0, 1}, {NULL, NULL, 0}};
/* wininet (Yatagarasu's ranking upload): no Internet here, every call fails */
const X2Hle x2_hle_wininet[] = {
    {"InternetOpenA", ret0, 5}, {"InternetOpenUrlA", ret0, 6}, {"InternetConnectA", ret0, 8},
    {"InternetReadFile", ret0, 4}, {"InternetCloseHandle", ret1, 1}, {"InternetAttemptConnect", ret1, 1},
    {"InternetFindNextFileA", ret0, 2}, {"FtpSetCurrentDirectoryA", ret0, 2}, {"FtpPutFileA", ret0, 5},
    {"FtpGetFileA", ret0, 7}, {"FtpFindFirstFileA", ret0, 5}, {"FtpDeleteFileA", ret0, 2}, {NULL, NULL, 0},
};
const X2Hle x2_hle_winspool[] = {
    {"OpenPrinterA", ret0, 3}, {"DocumentPropertiesA", retm1, 6}, {"ClosePrinter", ret1, 1}, {NULL, NULL, 0},
};
