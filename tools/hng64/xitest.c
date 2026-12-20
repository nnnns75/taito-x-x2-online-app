#include <windows.h>
#include <stdio.h>
typedef struct { WORD b; BYTE lt, rt; SHORT lx, ly, rx, ry; } PAD;
typedef struct { DWORD pk; PAD g; } ST;
int main(void) {
    HMODULE h = LoadLibraryA("xinput1_4.dll"); if (!h) h = LoadLibraryA("xinput1_3.dll");
    DWORD (WINAPI *get)(DWORD, ST *) = (void *)GetProcAddress(h, "XInputGetState");
    for (int t = 0; t < 8; t++) {
        for (DWORD i = 0; i < 4; i++) { ST s; DWORD r = get(i, &s); if (r == 0) printf("pad %lu connecte boutons=%04x lx=%d\n", i, s.g.b, s.g.lx); }
        fflush(stdout); Sleep(500);
    }
    printf("fin\n"); return 0;
}
