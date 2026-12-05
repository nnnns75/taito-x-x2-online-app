/* Noms et libellés des 46 rangs (x2-utf8fix.c sous Linux, x2-netwin.c sous Windows). RK_N défini avant. */
static const char *const rk_names[RK_N] = {"Beginner", "9th kyu", "8th kyu", "7th kyu", "6th kyu", "5th kyu", "4th kyu", "3rd kyu", "2nd kyu", "1st kyu",
    "1st dan", "2nd dan", "3rd dan", "Initiate", "Mentor", "Expert", "Grand Master", "Brawler", "Marauder", "Fighter", "Vanguard",
    "Warrior", "Vindicator", "Juggernaut", "Usurper", "Vanquisher", "Destroyer", "Savior", "Overlord", "Genbu", "Byakko", "Seiryu", "Suzaku",
    "Mighty Ruler", "Revered Ruler", "Divine Ruler", "Eternal Ruler", "Fujin", "Raijin", "Yaksa", "Ryujin", "Emperor", "Tekken King",
    "Tekken God", "True Tekken God", "Tekken God Prime"};
static const char *rk_ord(int k) { return k % 100 >= 11 && k % 100 <= 13 ? "th" : k % 10 == 1 ? "st" : k % 10 == 2 ? "nd" : k % 10 == 3 ? "rd" : "th"; }
static void rk_label(int r, char *b, unsigned long n) { /* « Beginner », « 3rd kyu », « 2nd Dan » ; sans libc (module Windows) */
    char t[32];
    unsigned long k = 0;
    if (r <= 0) {
        for (const char *c = "Beginner"; *c; c++) t[k++] = *c;
    } else {
        int v = r <= 9 ? 10 - r : r - 9;
        if (v >= 10) t[k++] = (char)('0' + v / 10);
        t[k++] = (char)('0' + v % 10);
        for (const char *c = rk_ord(v); *c; c++) t[k++] = *c;
        for (const char *c = r <= 9 ? " kyu" : " Dan"; *c; c++) t[k++] = *c;
    }
    if (!n) return;
    if (k > n - 1) k = n - 1;
    for (unsigned long i = 0; i < k; i++) b[i] = t[i];
    b[k] = 0;
}
