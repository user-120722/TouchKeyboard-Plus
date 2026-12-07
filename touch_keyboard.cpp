// Filename:touch_keyboard.cpp
// Original: Copyright (c) 江南一根葱, https://github.com/zwj4031/NB_TouchKeyboard
// Modified: Copyright (c) user-120722, https://github.com/user-120722/TouchKeyboard-Plus
// License: GPL-3.0 (see LICENSE file)
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#pragma comment(linker,"\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

int g_ww = 980, g_wh = 320;
int g_headerH = 36;
int g_keyGap = 4;
int g_keyHeight = 46;

#define KEY_AREA_X   6
#define KEY_AREA_W   (g_ww - 12)

#define TIMER_SLIDE     8823
#define TIMER_LONGPRESS 8825
#define TIMER_REPEAT    8826
#define TIMER_LEDS 8827

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

// Win11 圆角偏好（旧 SDK 未定义则手动定义）
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

// Win11 Modern Colors (RGB)
#define C_BG           0x1F1F1F
#define C_HDR          0x181818
#define C_KEY          0x2C2C2C
#define C_KEY_BORDER   0x3A3A3A
#define C_DARK         0x242424
#define C_HOVER        0x383838
#define C_HOT          0x0078D4
#define C_WHITE        0xF5F5F5
#define C_DIM          0xA0A0A0
#define C_SUBTEXT      0x40B0FF
#define C_BUBBLE_ITEM  0x333333
#define C_BUBBLE_BORDER 0x555555

enum KeyType {
    K_NORMAL, K_LETTER, K_MOD, K_CAPS, K_IME, K_MODE123,
    K_SPECIAL, K_ARROW, K_SPACE, K_HIDE, K_9KEY
};

struct KeyDef { int x, y, w, h; short vk; KeyType type; };

struct PopupBubble {
    BOOL active;
    int keyIdx;
    int selIdx;
    int cx, cy;
    wchar_t chars[5];
    int count;
};

static void ShowKB(BOOL show, BOOL isManual = FALSE);
static void SwitchMode();
static void RecreateFontsAndLayout();
static double GetSystemDpiScale();
static void InitWindowSizeForDpi();

// Global state
HINSTANCE   g_hInst = 0;
HWND        g_hWnd = 0;
BOOL        g_vis = FALSE;
BOOL        g_manualShow = FALSE;
BOOL        g_sh = FALSE, g_ct = FALSE, g_al = FALSE, g_cp = FALSE;
BOOL        g_win = FALSE;
BOOL        g_sym = FALSE;
BOOL        g_shortPress = FALSE;
int         g_hk = -1, g_pk = -1;
int         g_repeatKeyIdx = -1;
int         g_slideFrom = 0, g_slideTo = 0, g_slideStep = -1;
HANDLE      g_mutex = 0;
#define SLIDE_STEPS 8
#define SLIDE_MS 12
HFONT       g_f12 = 0, g_f13b = 0, g_f14 = 0, g_f14b = 0, g_f16b = 0, g_f18b = 0;

// 9-key state
BOOL        g_9key = FALSE;
PopupBubble g_bubble = {0};

#define MAX_KEYS 120
KeyDef g_keys[MAX_KEYS];
int g_nk = 0;

static const wchar_t* g_symText[26] = {
    L"1",L"2",L"3",L"4",L"5",L"6",L"7",L"8",L"9",L"0",
    L"@",L"#",L"$",L"%",L"&",L"-",L"+",L"(",L")",
    L"*",L"\"",L":",L";",L"!",L"?",L"~"
};

static const wchar_t* g_9keyChars[10] = {
    L"0+-_", L"1.,?!", L"abc2", L"def3", L"ghi4", L"jkl5", L"mno6", L"pqrs7", L"tuv8", L"wxyz9"
};

static double GetSystemDpiScale() {
    HDC hdc = GetDC(NULL);
    int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    ReleaseDC(NULL, hdc);
    if (dpiY < 96) dpiY = 96;
    return (double)dpiY / 96.0;
}

static void InitWindowSizeForDpi() {
    double dpiScale = GetSystemDpiScale();
    if (g_9key) {
        g_ww = (int)(420.0 * dpiScale);
        g_wh = (int)(360.0 * dpiScale);
    } else {
        g_ww = (int)(980.0 * dpiScale);
        g_wh = (int)(360.0 * dpiScale);
    }
}

// 给窗口应用圆角：优先 Win11 DWM 圆角，否则用 Rgn 裁剪
static void ApplyRoundedCorners(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return;

    // Win11 22H2+：系统级圆角（带抗锯齿）
    BOOL dwmOk = FALSE;
    HMODULE hDwm = LoadLibraryA("dwmapi.dll");
    if (hDwm) {
        typedef HRESULT (WINAPI *PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
        PFN_DwmSetWindowAttribute pSet =
            (PFN_DwmSetWindowAttribute)GetProcAddress(hDwm, "DwmSetWindowAttribute");
        if (pSet) {
            int pref = DWMWCP_ROUND;
            if (SUCCEEDED(pSet(hWnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref))))
                dwmOk = TRUE;
        }
        FreeLibrary(hDwm);
    }
    if (dwmOk) {
        SetWindowRgn(hWnd, NULL, TRUE);
        return;
    }

    // 回退：用圆角区域裁剪
    RECT rc;
    GetWindowRect(hWnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    double dpiScale = GetSystemDpiScale();
    int radius = (int)(14 * dpiScale);
    if (radius < 6) radius = 6;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;

    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, radius * 2, radius * 2);
    SetWindowRgn(hWnd, rgn, TRUE);
}

static int AddKey(int x, int y, int w, int h, short vk, KeyType type) {
    if (g_nk >= MAX_KEYS) return g_nk;
    KeyDef* k = &g_keys[g_nk++];
    k->x = x; k->y = y; k->w = w; k->h = h; k->vk = vk; k->type = type;
    return g_nk;
}

static void Build9Keys() {
    g_nk = 0;
    double dpiScale = GetSystemDpiScale();
    double baseH = 360.0 * dpiScale;
    double baseW = 420.0 * dpiScale;

    double scaleY = (double)g_wh / baseH;
    double scaleX = (double)g_ww / baseW;

    g_headerH = (int)(36.0 * dpiScale * scaleY); if (g_headerH < 28) g_headerH = 28;
    g_keyGap = (int)(4.0 * dpiScale * scaleX); if (g_keyGap < 2) g_keyGap = 2;

    int topPad = (int)(18.0 * dpiScale * scaleY);
    int y = g_headerH + topPad;
    int cols = 4;
    int cw = (KEY_AREA_W - (cols - 1) * g_keyGap) / cols;
    int rem = KEY_AREA_W - (cols - 1) * g_keyGap - cw * cols;
    int kh = (g_wh - g_headerH - topPad - 6 - 4 * g_keyGap) / 4;
    if (kh < 25) kh = 25;

    int w[4];
    for (int i = 0; i < cols; i++) w[i] = cw + (i < rem ? 1 : 0);

    short v0[4] = {0x31, 0x32, 0x33, 0x08};
    KeyType t0[4] = {K_9KEY, K_9KEY, K_9KEY, K_SPECIAL};
    int x = KEY_AREA_X;
    for (int i = 0; i < 4; i++) { AddKey(x, y, w[i], kh, v0[i], t0[i]); x += w[i] + g_keyGap; }
    y += kh + g_keyGap;

    short v1[4] = {0x34, 0x35, 0x36, 0x0D};
    KeyType t1[4] = {K_9KEY, K_9KEY, K_9KEY, K_SPECIAL};
    x = KEY_AREA_X;
    for (int i = 0; i < 4; i++) { AddKey(x, y, w[i], kh, v1[i], t1[i]); x += w[i] + g_keyGap; }
    y += kh + g_keyGap;

    short v2[4] = {0x37, 0x38, 0x39, 0x09};
    KeyType t2[4] = {K_9KEY, K_9KEY, K_9KEY, K_SPECIAL};
    x = KEY_AREA_X;
    for (int i = 0; i < 4; i++) { AddKey(x, y, w[i], kh, v2[i], t2[i]); x += w[i] + g_keyGap; }
    y += kh + g_keyGap;

    short v3[4] = {0, 0x30, 0x20, 0x10};
    KeyType t3[4] = {K_MODE123, K_9KEY, K_SPACE, K_MOD};
    x = KEY_AREA_X;
    for (int i = 0; i < 4; i++) { AddKey(x, y, w[i], kh, v3[i], t3[i]); x += w[i] + g_keyGap; }
}

static void BuildKeys() {
    if (g_9key) { Build9Keys(); return; }
    g_nk = 0;

    double dpiScale = GetSystemDpiScale();
    double baseW = 980.0 * dpiScale;
    double baseH = 320.0 * dpiScale;

    double scaleX = (double)g_ww / baseW;
    double scaleY = (double)g_wh / baseH;

    g_headerH = (int)(36.0 * dpiScale * scaleY); if (g_headerH < 28) g_headerH = 28;
    g_keyGap = (int)(4.0 * dpiScale * scaleX); if (g_keyGap < 2) g_keyGap = 2;
    g_keyHeight = (g_wh - g_headerH - 8 - 6 * g_keyGap) / 6;
    if (g_keyHeight < 20) g_keyHeight = 20;

    int y = g_headerH + g_keyGap + 2;

    {
        int aw = (KEY_AREA_W - 11 * g_keyGap) / 12;
        int rem = KEY_AREA_W - 11 * g_keyGap - aw * 12;
        int w[12];
        for (int i = 0; i < 12; i++) w[i] = aw + (i < rem ? 1 : 0);
        short v[12] = {0x70,0x71,0x72,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x7B};
        KeyType t[12];
        for (int i = 0; i < 12; i++) t[i] = K_SPECIAL;
        int x = KEY_AREA_X;
        for (int i = 0; i < 12; i++) { AddKey(x, y, w[i], g_keyHeight, v[i], t[i]); x += w[i] + g_keyGap; }
    }

    y += g_keyHeight + g_keyGap;

    {
        int fixed = (int)((52 + 55 + 65) * dpiScale * scaleX);
        int aw = (KEY_AREA_W - fixed - 14 * g_keyGap) / 12;
        int rem = KEY_AREA_W - fixed - 14 * g_keyGap - aw * 12;
        int w[15]; w[0] = (int)(52 * dpiScale * scaleX);
        for (int i = 1; i <= 10; i++) w[i] = aw + (i <= rem ? 1 : 0);
        w[11] = aw; w[12] = aw; w[13] = (int)(55 * dpiScale * scaleX); w[14] = (int)(65 * dpiScale * scaleX);
        short v[15] = {0x1B,0x31,0x32,0x33,0x34,0x35,0x36,0x37,0x38,0x39,0x30,0xBD,0xBB,0x2E,0x08};
        KeyType t[15] = {K_SPECIAL, K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_NORMAL,K_SPECIAL,K_SPECIAL};
        int x = KEY_AREA_X;
        for (int i = 0; i < 15; i++) { AddKey(x, y, w[i], g_keyHeight, v[i], t[i]); x += w[i] + g_keyGap; }
    }
    y += g_keyHeight + g_keyGap;

    {
        int fixed = (int)(65 * dpiScale * scaleX);
        int aw = (KEY_AREA_W - fixed - 13 * g_keyGap) / 13;
        int rem = KEY_AREA_W - fixed - 13 * g_keyGap - aw * 13;
        int w[14]; w[0] = (int)(65 * dpiScale * scaleX);
        for (int i = 1; i <= 13; i++) w[i] = aw + (i <= rem ? 1 : 0);
        short v[14] = {0x09,0x51,0x57,0x45,0x52,0x54,0x59,0x55,0x49,0x4F,0x50,0xDB,0xDD,0xDC};
        KeyType t[14] = {K_SPECIAL, K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_NORMAL,K_NORMAL,K_NORMAL};
        int x = KEY_AREA_X;
        for (int i = 0; i < 14; i++) { AddKey(x, y, w[i], g_keyHeight, v[i], t[i]); x += w[i] + g_keyGap; }
    }
    y += g_keyHeight + g_keyGap;

    {
        int fixed = (int)((75 + 85) * dpiScale * scaleX);
        int aw = (KEY_AREA_W - fixed - 12 * g_keyGap) / 11;
        int rem = KEY_AREA_W - fixed - 12 * g_keyGap - aw * 11;
        int w[13]; w[0] = (int)(75 * dpiScale * scaleX);
        for (int i = 1; i <= 11; i++) w[i] = aw + (i <= rem ? 1 : 0);
        w[12] = (int)(85 * dpiScale * scaleX);
        short v[13] = {0x14,0x41,0x53,0x44,0x46,0x47,0x48,0x4A,0x4B,0x4C,0xBA,0xDE,0x0D};
        KeyType t[13] = {K_CAPS, K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_NORMAL,K_NORMAL,K_SPECIAL};
        int x = KEY_AREA_X;
        for (int i = 0; i < 13; i++) { AddKey(x, y, w[i], g_keyHeight, v[i], t[i]); x += w[i] + g_keyGap; }
    }
    y += g_keyHeight + g_keyGap;

    {
        int fixed = (int)((85 + 85) * dpiScale * scaleX);
        int aw = (KEY_AREA_W - fixed - 11 * g_keyGap) / 10;
        int rem = KEY_AREA_W - fixed - 11 * g_keyGap - aw * 10;
        int w[12]; w[0] = (int)(85 * dpiScale * scaleX);
        for (int i = 1; i <= 10; i++) w[i] = aw + (i <= rem ? 1 : 0);
        w[11] = (int)(85 * dpiScale * scaleX);
        short v[12] = {0xA0, 0x5A,0x58,0x43,0x56,0x42,0x4E,0x4D,0xBC,0xBE,0xBF, 0xA1};
        KeyType t[12] = {K_MOD, K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_LETTER,K_NORMAL,K_NORMAL,K_NORMAL,K_MOD};
        int x = KEY_AREA_X;
        for (int i = 0; i < 12; i++) { AddKey(x, y, w[i], g_keyHeight, v[i], t[i]); x += w[i] + g_keyGap; }
    }
    y += g_keyHeight + g_keyGap;

    {
        int fixedWidths = (int)((65 + 55 + 50 + 50 + 45 + 45 + 45 + 45 + 50) * dpiScale * scaleX);
        int totalGaps = 9 * g_keyGap;
        int spaceW = KEY_AREA_W - fixedWidths - totalGaps;

        int w[10] = {(int)(65 * dpiScale * scaleX), (int)(55 * dpiScale * scaleX), (int)(50 * dpiScale * scaleX), (int)(50 * dpiScale * scaleX), spaceW,
                    (int)(45 * dpiScale * scaleX), (int)(45 * dpiScale * scaleX), (int)(45 * dpiScale * scaleX), (int)(45 * dpiScale * scaleX), (int)(50 * dpiScale * scaleX)};
        short v[10] = {0, 0x11, 0x5B, 0x12, 0x20, 0x26, 0x28, 0x25, 0x27, 0};
        KeyType t[10] = {K_MODE123, K_MOD, K_MOD, K_MOD, K_SPACE, K_ARROW, K_ARROW, K_ARROW, K_ARROW, K_HIDE};

        int x = KEY_AREA_X;
        for (int i = 0; i < 10; i++) {
            AddKey(x, y, w[i], g_keyHeight, v[i], t[i]);
            x += w[i] + g_keyGap;
        }
    }
}

static void SwitchMode() {
    g_9key = !g_9key;
    InitWindowSizeForDpi();
    RECT work = {0};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int sx = work.left + ((work.right - work.left) - g_ww) / 2;
    int sy = work.bottom - g_wh - 6;
    SetWindowPos(g_hWnd, HWND_TOPMOST, sx, sy, g_ww, g_wh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RecreateFontsAndLayout();
    ApplyRoundedCorners(g_hWnd);
    InvalidateRect(g_hWnd, 0, TRUE);
}

static HFONT MakeFont(int size, BOOL bold) {
    HDC hdc = GetDC(0);
    int h = -MulDiv(size, 96, 72);
    ReleaseDC(0, hdc);
    return CreateFontW(h, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
}

static void RecreateFontsAndLayout() {
    if (g_f12) DeleteObject(g_f12);
    if (g_f13b) DeleteObject(g_f13b);
    if (g_f14) DeleteObject(g_f14);
    if (g_f14b) DeleteObject(g_f14b);
    if (g_f16b) DeleteObject(g_f16b);
    if (g_f18b) DeleteObject(g_f18b);

    double dpiScale = GetSystemDpiScale();
    double baseH = g_9key ? (360.0 * dpiScale) : (360.0 * dpiScale);
    double scaleY = (double)g_wh / baseH;
    if (scaleY < 0.4) scaleY = 0.4;

    double finalFontScale = dpiScale * scaleY;

    g_f12  = MakeFont((int)(12 * finalFontScale), 0);
    g_f13b = MakeFont((int)(13 * finalFontScale), 1);
    g_f14  = MakeFont((int)(14 * finalFontScale), 0);
    g_f14b = MakeFont((int)(14 * finalFontScale), 1);
    g_f16b = MakeFont((int)(16 * finalFontScale), 1);
    g_f18b = MakeFont((int)(18 * finalFontScale), 1);

    BuildKeys();
}

static void Fill(HDC dc, int x, int y, int w, int h, DWORD c) {
    RECT r = {x, y, x + w, y + h};
    HBRUSH br = CreateSolidBrush(c);
    FillRect(dc, &r, br);
    DeleteObject(br);
}

static void DrawRoundRect(HDC dc, int x, int y, int w, int h, DWORD fillC, DWORD borderC, int radius) {
    HPEN p = CreatePen(PS_SOLID, 1, borderC);
    HPEN op = (HPEN)SelectObject(dc, p);
    HBRUSH b = CreateSolidBrush(fillC);
    HBRUSH ob = (HBRUSH)SelectObject(dc, b);
    RoundRect(dc, x, y, x + w, y + h, radius, radius);
    SelectObject(dc, ob); DeleteObject(b);
    SelectObject(dc, op); DeleteObject(p);
}

static void DrawTextC(HDC dc, int x, int y, int w, int h, const wchar_t* s, HFONT f, DWORD c) {
    RECT r = {x, y, x + w, y + h};
    SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    DrawTextW(dc, s, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static wchar_t GetSymForKey(short vk, BOOL shifted) {
    struct { short vk; wchar_t n, s; } map[] = {
        {0x31,L'1',L'!'},{0x32,L'2',L'@'},{0x33,L'3',L'#'},{0x34,L'4',L'$'},{0x35,L'5',L'%'},
        {0x36,L'6',L'^'},{0x37,L'7',L'&'},{0x38,L'8',L'*'},{0x39,L'9',L'('},{0x30,L'0',L')'},
        {0xBD,L'-',L'_'},{0xBB,L'=',L'+'},{0xDB,L'[',L'{'},{0xDD,L']',L'}'},{0xDC,L'\\',L'|'},
        {0xBA,L';',L':'},{0xDE,L'\'',L'"'},{0xBC,L',',L'<'},{0xBE,L'.',L'>'},{0xBF,L'/',L'?'},
    };
    for (size_t i = 0; i < sizeof(map)/sizeof(map[0]); i++)
        if (map[i].vk == vk) return shifted ? map[i].s : map[i].n;
    return 0;
}

static const wchar_t* LetterKeyText(short vk) {
    if (g_sym) {
        int idx = (vk >= 0x41 && vk <= 0x5A) ? (vk - 0x41) : 0;
        if (idx < 26) return g_symText[idx];
        return L"?";
    }
    BOOL upper = g_cp;
    if (g_sh) upper = !upper;
    static wchar_t buf[2];
    buf[0] = (vk >= 0x41 && vk <= 0x5A) ? (upper ? vk : vk + 32) : vk;
    buf[1] = 0;
    return buf;
}

static const wchar_t* KeyText(const KeyDef* k) {
    static wchar_t buf[16];
    if (k->type == K_LETTER) {
        return LetterKeyText(k->vk);
    }
    if (k->type == K_NORMAL) {
        wchar_t ch = GetSymForKey(k->vk, g_sh);
        if (ch) { buf[0] = ch; buf[1] = 0; return buf; }
    }
    switch (k->vk) {
        case 0x1B: return L"Esc";
        case 0x2E: return L"Del";
        case 0x08: return L"←";
        case 0x09: return L"Tab";
        case 0x0D: return L"Enter";
        case 0x14: return L"Caps";
        case 0x10: case 0xA0: case 0xA1: return L"Shift";
        case 0x11: return L"Ctrl";
        case 0x12: return L"Alt";
        case 0x5B: return L"Win";
        case 0x20: return L"空格";
        case 0x25: return L"←";
        case 0x26: return L"↑";
        case 0x27: return L"→";
        case 0x28: return L"↓";
        case 0x70: return L"F1";
        case 0x71: return L"F2";
        case 0x72: return L"F3";
        case 0x73: return L"F4";
        case 0x74: return L"F5";
        case 0x75: return L"F6";
        case 0x76: return L"F7";
        case 0x77: return L"F8";
        case 0x78: return L"F9";
        case 0x79: return L"F10";
        case 0x7A: return L"F11";
        case 0x7B: return L"F12";
    }
    if (k->type == K_MODE123) return g_sym ? L"abc" : L"&123";
    if (k->type == K_HIDE) return L"收起";
    if (k->type == K_SPACE) return L"空格";
    return L"";
}

static BOOL IsActive(const KeyDef* k) {
    if (k->vk == 0x14 && g_cp) return TRUE;
    if ((k->vk == 0x10 || k->vk == 0xA0 || k->vk == 0xA1) && g_sh && !g_shortPress) return TRUE;
    if (k->vk == 0x11 && g_ct && !g_shortPress) return TRUE;
    if (k->vk == 0x12 && g_al && !g_shortPress) return TRUE;
    if (k->vk == 0x5B && g_win && !g_shortPress) return TRUE;
    if (k->type == K_MODE123 && g_sym) return TRUE;
    return FALSE;
}

static void SendKey(BYTE vk, BOOL sh, BOOL ct, BOOL al) {
    BYTE sc = MapVirtualKeyA(vk, 0);
    DWORD flags = 0;
    if (vk == 0xA1 || vk == 0xA3 || vk == 0xA5) {
        flags |= KEYEVENTF_EXTENDEDKEY;
    }

    // 注意：Win 键锁存由 K_MOD 分支独立管理，此处不再处理 g_win，
    // 避免把已按住的 VK_LWIN 提前抬起。
    if (ct) keybd_event(VK_CONTROL, 0, 0, 0);
    if (al) keybd_event(VK_MENU, 0, 0, 0);
    if (sh) keybd_event(VK_SHIFT, 0, 0, 0);

    keybd_event(vk, sc, flags, 0);
    keybd_event(vk, sc, flags | KEYEVENTF_KEYUP, 0);

    if (sh) keybd_event(VK_SHIFT, 0, KEYEVENTF_KEYUP, 0);
    if (al) keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
    if (ct) keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
}

static void SendChar(wchar_t ch) {
    INPUT in[2] = {};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wScan = ch;
    in[0].ki.dwFlags = KEYEVENTF_UNICODE;
    in[1].type = INPUT_KEYBOARD;
    in[1].ki.wScan = ch;
    in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

static void DoKeyAction(const KeyDef* k, BOOL isDown) {
    if (!k) return;
    switch (k->type) {
    case K_LETTER:
        if (g_ct || g_al) {
            SendKey(k->vk, g_sh, g_ct, g_al);
            g_ct = FALSE; g_al = FALSE; g_sh = FALSE;
        } else if (g_sym) {
            int idx = (k->vk >= 0x41 && k->vk <= 0x5A) ? k->vk - 0x41 : 0;
            SendChar(g_symText[idx][0]);
        } else {
            BOOL us = g_sh ? !(GetKeyState(VK_CAPITAL) & 1) : FALSE;
            SendKey(k->vk, us, FALSE, FALSE);
            if (g_sh) g_sh = FALSE;
        }
        break;
    case K_NORMAL:
        SendKey(k->vk, g_sh, g_ct, g_al);
        g_sh = FALSE; g_ct = FALSE; g_al = FALSE;
        break;
    case K_SPECIAL:
        SendKey(k->vk, g_sh, g_ct, g_al);
        if (k->vk != 0x14 && k->vk != 0x5B) { g_sh = FALSE; g_ct = FALSE; g_al = FALSE; }
        break;
    case K_MOD:
        if (k->vk == 0x5B) {
            // Win 键特殊处理：直接发送/锁存 VK_LWIN
            if (g_shortPress) {
                keybd_event(VK_LWIN, 0x5B, KEYEVENTF_EXTENDEDKEY, 0);
                keybd_event(VK_LWIN, 0x5B, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
                g_win = FALSE;
            } else {
                g_win = !g_win;
                if (g_win) {
                    keybd_event(VK_LWIN, 0x5B, KEYEVENTF_EXTENDEDKEY, 0);
                } else {
                    keybd_event(VK_LWIN, 0x5B, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
                }
            }
        } else if (g_shortPress) {
            SendKey(k->vk, FALSE, FALSE, FALSE);
            if (k->vk == 0x10 || k->vk == 0xA0 || k->vk == 0xA1) g_sh = FALSE;
            if (k->vk == 0x11) g_ct = FALSE;
            if (k->vk == 0x12) g_al = FALSE;
        } else {
            if (k->vk == 0x10 || k->vk == 0xA0 || k->vk == 0xA1) g_sh = !g_sh;
            else if (k->vk == 0x11) g_ct = !g_ct;
            else if (k->vk == 0x12) g_al = !g_al;
        }
        break;
    case K_CAPS:
        SendKey(0x14, FALSE, FALSE, FALSE);
        g_cp = (GetKeyState(VK_CAPITAL) & 1) != 0;
        break;
    case K_9KEY:
        if (!isDown) {
            int d = (k->vk >= 0x30 && k->vk <= 0x39) ? (k->vk - 0x30) : 0;
            SendChar(g_9keyChars[d][0]);
        }
        break;
    case K_MODE123: g_sym = !g_sym; break;
    case K_IME: SwitchMode(); break;
    case K_ARROW: SendKey(k->vk, FALSE, FALSE, FALSE); break;
    case K_SPACE: SendKey(0x20, FALSE, g_ct, g_al); g_ct = FALSE; g_al = FALSE; break;
    case K_HIDE:
        if (g_win) {
            keybd_event(VK_LWIN, 0x5B, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
            g_win = FALSE;
        }
        if (g_hWnd) DestroyWindow(g_hWnd);
        break;
    default: break;
    }
}

static void TriggerLongPressBubble(int keyIdx) {
    if (!g_9key) return;
    if (keyIdx < 0 || keyIdx >= g_nk) return;
    const KeyDef* k = &g_keys[keyIdx];
    if (k->type != K_9KEY) return;

    g_bubble.keyIdx = keyIdx;
    g_bubble.count = 5;
    g_bubble.selIdx = 0;
    g_bubble.cx = k->x + k->w / 2;
    g_bubble.cy = k->y + k->h / 2;

    double dpiScale = GetSystemDpiScale();
    int itemW = (int)(56 * dpiScale), itemH = (int)(56 * dpiScale);
    int R = (int)(62 * dpiScale);

    int minCx = itemW / 2 + R + 6;
    int maxCx = g_ww - (itemW / 2 + R + 6);
    int minCy = g_headerH + itemH / 2 + R + 4;
    int maxCy = g_wh - (itemH / 2 + R + 4);

    if (g_bubble.cx < minCx) g_bubble.cx = minCx;
    if (g_bubble.cx > maxCx) g_bubble.cx = maxCx;
    if (g_bubble.cy < minCy) g_bubble.cy = minCy;
    if (g_bubble.cy > maxCy) g_bubble.cy = maxCy;

    memset(g_bubble.chars, 0, sizeof(g_bubble.chars));

    int d = (k->vk >= 0x30 && k->vk <= 0x39) ? (k->vk - 0x30) : 0;
    const wchar_t* set = g_9keyChars[d];
    if (d == 1) {
        g_bubble.chars[0] = L'1'; g_bubble.chars[1] = L'.';
        g_bubble.chars[2] = L','; g_bubble.chars[3] = L'?'; g_bubble.chars[4] = L'!';
    } else if (d == 0) {
        g_bubble.chars[0] = L'0'; g_bubble.chars[1] = L'+';
        g_bubble.chars[2] = L'-'; g_bubble.chars[3] = L'_'; g_bubble.chars[4] = L'0';
    } else {
        int len = (int)wcslen(set);
        g_bubble.chars[0] = set[0];
        g_bubble.chars[1] = set[0];
        g_bubble.chars[2] = (len > 1) ? set[1] : set[0];
        g_bubble.chars[3] = (len > 2) ? set[2] : set[0];
        g_bubble.chars[4] = (len > 3) ? set[3] : set[0];
    }

    g_bubble.active = TRUE;
    InvalidateRect(g_hWnd, 0, TRUE);
}

// ========== Header Layout（无菜单、无最小化/关闭） ==========
#define HDR_IME   1001
#define HDR_SHORT 1005

static int HitHeader(int x, int y) {
    if (y < 0 || y >= g_headerH) return -1;

    double dpiScale = GetSystemDpiScale();
    double baseW = g_9key ? (420.0 * dpiScale) : (980.0 * dpiScale);
    double scaleX = (double)g_ww / baseW;

    int rMargin = (int)(6 * dpiScale * scaleX);
    int gap     = (int)(6 * dpiScale * scaleX);

    int wMode  = (int)(92 * dpiScale * scaleX);
    int wShort = (int)(82 * dpiScale * scaleX);

    int xMode  = g_ww - rMargin - wMode;
    int xShort = xMode - gap - wShort;

    if (x >= xMode && x < g_ww) return HDR_IME;
    if (x >= xShort && x < xMode) return HDR_SHORT;

    return -1;
}
// 左上角状态灯：Num / Cap / Scr
static void DrawStatusLights(HDC dc) {
    double dpiScale = GetSystemDpiScale();
    double baseW = g_9key ? (420.0 * dpiScale) : (980.0 * dpiScale);
    double scaleX = (double)g_ww / baseW;
    double scaleY = (double)g_wh / (g_9key ? (360.0 * dpiScale) : (320.0 * dpiScale));

    int dotR    = (int)(5 * dpiScale * scaleY);   if (dotR < 3) dotR = 3;
    int labelW  = (int)(42 * dpiScale * scaleX);  if (labelW < 30) labelW = 30;
    int gap     = (int)(4 * dpiScale * scaleX);   if (gap < 2) gap = 2;
    int itemGap = (int)(16 * dpiScale * scaleX);  if (itemGap < 8) itemGap = 8;
    int cy      = g_headerH / 2;
    int x       = (int)(10 * dpiScale * scaleX);
    int dotD    = dotR * 2;

    struct { const wchar_t* name; BOOL on; } items[3] = {
        { L"Num", (GetKeyState(VK_NUMLOCK) & 1) != 0 },
        { L"Cap", (GetKeyState(VK_CAPITAL) & 1) != 0 },
        { L"Scr", (GetKeyState(VK_SCROLL)  & 1) != 0 },
    };

    for (int i = 0; i < 3; i++) {
        // 圆点
        HBRUSH br = CreateSolidBrush(items[i].on ? C_HOT : C_DARK);
        HBRUSH oldBr = (HBRUSH)SelectObject(dc, br);
        Ellipse(dc, x, cy - dotR, x + dotD, cy + dotR);
        SelectObject(dc, oldBr);
        DeleteObject(br);

        // 标签
        RECT r = { x + dotD + gap, 0, x + dotD + gap + labelW, g_headerH };
        SelectObject(dc, g_f12);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, items[i].on ? C_WHITE : C_DIM);
        DrawTextW(dc, items[i].name, -1, &r,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        x += dotD + gap + labelW + itemGap;
    }
}

static void DrawHeader(HDC dc) {
    Fill(dc, 0, 0, g_ww, g_headerH, C_HDR);
    DrawStatusLights(dc);
    double dpiScale = GetSystemDpiScale();
    double baseW = g_9key ? (420.0 * dpiScale) : (980.0 * dpiScale);
    double scaleX = (double)g_ww / baseW;
    double scaleY = (double)g_wh / (g_9key ? (360.0 * dpiScale) : (320.0 * dpiScale));

    int rMargin = (int)(6 * dpiScale * scaleX);
    int gap     = (int)(6 * dpiScale * scaleX);
    int btnH    = g_headerH - (int)(12 * dpiScale * scaleY);
    if (btnH < 22) btnH = 22;
    int btnY    = (g_headerH - btnH) / 2;

    int wMode  = (int)(92 * dpiScale * scaleX);
    int wShort = (int)(82 * dpiScale * scaleX);

    int xMode  = g_ww - rMargin - wMode;
    int xShort = xMode - gap - wShort;

    // 短按开关
    DWORD shortBg = g_shortPress ? C_HOT : C_KEY;
    DrawRoundRect(dc, xShort, btnY, wShort, btnH, shortBg, C_KEY_BORDER, btnH / 2);
    DrawTextC(dc, xShort, btnY, wShort, btnH, g_shortPress ? L"短按:开" : L"短按:关", g_f12, C_WHITE);

    // 模式切换
    DWORD modeBg = g_9key ? C_HOT : C_KEY;
    DrawRoundRect(dc, xMode, btnY, wMode, btnH, modeBg, C_KEY_BORDER, btnH / 2);
    DrawTextC(dc, xMode, btnY, wMode, btnH, g_9key ? L"全键盘" : L"九宫格", g_f12, C_WHITE);
}

static void DrawKeys(HDC dc) {
    for (int i = 0; i < g_nk; i++) {
        const KeyDef* k = &g_keys[i];
        BOOL active = IsActive(k);
        BOOL pressed = (i == g_pk);
        BOOL hover = (i == g_hk);

        DWORD bg = C_KEY;
        if (active || pressed) bg = C_HOT;
        else if (hover) bg = C_HOVER;
        else {
            int dt[] = {K_SPECIAL, K_CAPS, K_MOD, K_ARROW, K_HIDE, K_MODE123};
            for (size_t j = 0; j < sizeof(dt)/sizeof(dt[0]); j++)
                if (k->type == dt[j]) { bg = C_DARK; break; }
        }

        DrawRoundRect(dc, k->x, k->y, k->w, k->h, bg, C_KEY_BORDER, 8);

        if (k->type == K_9KEY) {
            int d = (k->vk >= 0x30 && k->vk <= 0x39) ? (k->vk - 0x30) : 0;
            wchar_t digit[2] = {(wchar_t)(L'0' + d), 0};

            RECT rd = {k->x, k->y + 4, k->x + k->w, k->y + (int)(30 * GetSystemDpiScale())};
            SelectObject(dc, g_f18b);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, C_WHITE);
            DrawTextW(dc, digit, -1, &rd, DT_CENTER | DT_SINGLELINE);

            RECT rl = {k->x, k->y + (int)(32 * GetSystemDpiScale()), k->x + k->w, k->y + k->h - 4};
            SelectObject(dc, g_f12);
            SetTextColor(dc, C_SUBTEXT);
            DrawTextW(dc, g_9keyChars[d], -1, &rl, DT_CENTER | DT_SINGLELINE);
        } else {
            const wchar_t* txt = KeyText(k);
            HFONT f = g_f14b;
            if (k->type == K_HIDE || k->type == K_ARROW) f = g_f14b;
            if (k->vk == 0x08) f = g_f18b;
            if (k->vk == 0x0D) f = g_f13b;
            if (k->vk == 0x20 || k->type == K_SPACE) f = g_f14b;
            DrawTextC(dc, k->x, k->y, k->w, k->h, txt, f, C_WHITE);
        }
    }

    if (g_bubble.active && g_bubble.count > 0) {
        double dpiScale = GetSystemDpiScale();
        int itemW = (int)(56 * dpiScale), itemH = (int)(56 * dpiScale);
        int R = (int)(62 * dpiScale);

        struct Pos { int x, y; } pos[5] = {
            {g_bubble.cx - itemW/2, g_bubble.cy - itemH/2},
            {g_bubble.cx - itemW/2, g_bubble.cy - itemH/2 - R},
            {g_bubble.cx - itemW/2 + R, g_bubble.cy - itemH/2},
            {g_bubble.cx - itemW/2, g_bubble.cy - itemH/2 + R},
            {g_bubble.cx - itemW/2 - R, g_bubble.cy - itemH/2}
        };

        for (int i = 0; i < 5; i++) {
            if (g_bubble.chars[i] == 0) continue;
            BOOL sel = (i == g_bubble.selIdx);

            DWORD fillC = sel ? C_HOT : C_BUBBLE_ITEM;
            DWORD borderC = sel ? C_WHITE : C_BUBBLE_BORDER;
            DrawRoundRect(dc, pos[i].x, pos[i].y, itemW, itemH, fillC, borderC, 10);

            wchar_t str[2] = {g_bubble.chars[i], 0};
            DrawTextC(dc, pos[i].x, pos[i].y, itemW, itemH, str, g_f18b, C_WHITE);
        }
    }
}

static int HitKey(int x, int y) {
    for (int i = 0; i < g_nk; i++) {
        const KeyDef* k = &g_keys[i];
        if (x >= k->x && x < k->x + k->w && y >= k->y && y < k->y + k->h)
            return i;
    }
    return -1;
}

static void ShowKB(BOOL show, BOOL isManual) {
    if (!g_hWnd) return;
    KillTimer(g_hWnd, TIMER_SLIDE);
    RECT work = {0};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int sx = work.left + ((work.right - work.left) - g_ww) / 2;
    int targetY = work.bottom - g_wh - 6;

    if (show) {
        if (isManual) g_manualShow = TRUE;
        if (g_vis) {
            SetWindowPos(g_hWnd, HWND_TOPMOST, sx, targetY, g_ww, g_wh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            return;
        }
        g_vis = TRUE;
        g_slideFrom = work.bottom;
        g_slideTo = targetY;
        g_slideStep = 0;
        SetWindowPos(g_hWnd, HWND_TOPMOST, sx, g_slideFrom, g_ww, g_wh, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        SetTimer(g_hWnd, TIMER_SLIDE, SLIDE_MS, 0);
    } else {
        if (!g_vis) return;
        g_manualShow = FALSE;
        RECT rc; GetWindowRect(g_hWnd, &rc);
        g_slideFrom = rc.top;
        g_slideTo = work.bottom;
        g_slideStep = 0;
        SetTimer(g_hWnd, TIMER_SLIDE, SLIDE_MS, 0);
    }
}

// 退出时直接退出
static void PromptCloseAction(HWND hWnd) {
    DestroyWindow(hWnd);
}

static HICON LoadMainIcon(int size) {
    HICON h = (HICON)LoadImageA(g_hInst, MAKEINTRESOURCE(100), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
    if (!h) {
        h = (HICON)LoadImageA(NULL, "winres\\main.ico", IMAGE_ICON, size, size, LR_LOADFROMFILE);
    }
    if (!h) {
        h = (HICON)LoadImageA(NULL, "main.ico", IMAGE_ICON, size, size, LR_LOADFROMFILE);
    }
    if (!h) {
        h = LoadIconA(NULL, IDI_APPLICATION);
    }
    return h;
}

static void OnLDown(HWND hWnd, int x, int y) {
    int hh = HitHeader(x, y);
    if (hh >= 0) {
        switch (hh) {
        case HDR_IME: SwitchMode(); break;
        case HDR_SHORT: g_shortPress = !g_shortPress; InvalidateRect(hWnd, 0, TRUE); break;
        }
        return;
    }

    int ki = HitKey(x, y);
    if (ki < 0) return;
    g_pk = ki;
    g_bubble.active = FALSE;
    const KeyDef* k = &g_keys[ki];

    if (g_9key && k->type == K_9KEY) {
        if (g_shortPress) {
            TriggerLongPressBubble(ki);
        } else {
            SetTimer(hWnd, TIMER_LONGPRESS, 180, NULL);
        }
    } else {
        DoKeyAction(k, TRUE);

        if (k->vk == 0x08 || k->vk == 0x2E || k->vk == 0x20 || k->type == K_ARROW) {
            g_repeatKeyIdx = ki;
            SetTimer(hWnd, TIMER_REPEAT, 350, NULL);
        }
    }
    InvalidateRect(hWnd, 0, TRUE);
}

static void OnLUp(HWND hWnd, int x, int y) {
    KillTimer(hWnd, TIMER_LONGPRESS);
    KillTimer(hWnd, TIMER_REPEAT);

    if (g_bubble.active) {
        if (g_bubble.selIdx >= 0 && g_bubble.selIdx < 5) {
            wchar_t ch = g_bubble.chars[g_bubble.selIdx];
            if (ch != 0) SendChar(ch);
        }
        g_bubble.active = FALSE;
        g_pk = -1;
        InvalidateRect(hWnd, 0, TRUE);
        return;
    }

    if (g_pk >= 0) {
        int ki = g_pk;
        g_pk = -1;
        const KeyDef* k = &g_keys[ki];
        if (g_9key && k->type == K_9KEY) {
            DoKeyAction(k, FALSE);
        }
        InvalidateRect(hWnd, 0, TRUE);
    }
}

static void OnMMove(HWND hWnd, int x, int y) {
    if (g_bubble.active) {
        int dx = x - g_bubble.cx;
        int dy = y - g_bubble.cy;
        int distSq = dx * dx + dy * dy;
        int newSel = 0;

        if (distSq > 22 * 22) {
            if (abs(dx) > abs(dy)) {
                newSel = (dx > 0) ? 2 : 4;
            } else {
                newSel = (dy > 0) ? 3 : 1;
            }
        }

        if (newSel != g_bubble.selIdx) {
            g_bubble.selIdx = newSel;
            InvalidateRect(hWnd, 0, TRUE);
        }
        return;
    }

    int nk = HitKey(x, y);
    if (nk != g_hk) {
        g_hk = nk;
        InvalidateRect(hWnd, 0, TRUE);
    }
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_CREATE: {
        g_hWnd = hWnd;
        InitWindowSizeForDpi();
        RecreateFontsAndLayout();
        SetWindowLong(hWnd, GWL_EXSTYLE,
            GetWindowLong(hWnd, GWL_EXSTYLE) |
            WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST);
        SetLayeredWindowAttributes(hWnd, 0, 255, LWA_ALPHA);
        SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        ApplyRoundedCorners(hWnd);
        SetTimer(hWnd, TIMER_LEDS, 500, NULL);
        return 0;
    }
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_GETMINMAXINFO: {
        LPMINMAXINFO mmi = (LPMINMAXINFO)l;
        double dpiScale = GetSystemDpiScale();
        if (g_9key) {
            mmi->ptMinTrackSize.x = (int)(280 * dpiScale);
            mmi->ptMinTrackSize.y = (int)(240 * dpiScale);
        } else {
            mmi->ptMinTrackSize.x = (int)(500 * dpiScale);
            mmi->ptMinTrackSize.y = (int)(240 * dpiScale);
        }
        return 0;
    }
    case WM_DPICHANGED: {
        RECT* prcNew = (RECT*)l;
        SetWindowPos(hWnd, HWND_TOPMOST,
            prcNew->left, prcNew->top,
            prcNew->right - prcNew->left,
            prcNew->bottom - prcNew->top,
            SWP_NOACTIVATE);
        RecreateFontsAndLayout();
        ApplyRoundedCorners(hWnd);
        InvalidateRect(hWnd, NULL, TRUE);
        return 0;
    }
    case WM_SIZE: {
        g_ww = LOWORD(l);
        g_wh = HIWORD(l);
        if (g_ww > 0 && g_wh > 0) {
            RecreateFontsAndLayout();
            ApplyRoundedCorners(hWnd);
            InvalidateRect(hWnd, NULL, TRUE);
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hWnd, &ps);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, g_ww, g_wh);
        HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

        Fill(mem, 0, 0, g_ww, g_wh, C_BG);
        DrawHeader(mem);
        DrawKeys(mem);

        BitBlt(dc, 0, 0, g_ww, g_wh, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_NCHITTEST: {
        POINT pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(hWnd, &pt);
        int b = (int)(8 * GetSystemDpiScale());

        if (pt.x < b && pt.y < b) return HTTOPLEFT;
        if (pt.x >= g_ww - b && pt.y < b) return HTTOPRIGHT;
        if (pt.x < b && pt.y >= g_wh - b) return HTBOTTOMLEFT;
        if (pt.x >= g_ww - b && pt.y >= g_wh - b) return HTBOTTOMRIGHT;
        if (pt.x < b) return HTLEFT;
        if (pt.x >= g_ww - b) return HTRIGHT;
        if (pt.y < b) return HTTOP;
        if (pt.y >= g_wh - b) return HTBOTTOM;

        if (pt.y >= 0 && pt.y < g_headerH) {
            if (HitHeader(pt.x, pt.y) < 0) return HTCAPTION;
        }
        return HTCLIENT;
    }
    case WM_LBUTTONDOWN: OnLDown(hWnd, GET_X_LPARAM(l), GET_Y_LPARAM(l)); return 0;
    case WM_LBUTTONUP: OnLUp(hWnd, GET_X_LPARAM(l), GET_Y_LPARAM(l)); return 0;
    case WM_MOUSEMOVE: OnMMove(hWnd, GET_X_LPARAM(l), GET_Y_LPARAM(l)); return 0;
    case WM_TIMER:
        if (w == TIMER_LONGPRESS) {
            KillTimer(hWnd, TIMER_LONGPRESS);
            if (g_pk >= 0) TriggerLongPressBubble(g_pk);
        } else if (w == TIMER_REPEAT) {
            SetTimer(hWnd, TIMER_REPEAT, 40, NULL);
            if (g_pk >= 0 && g_pk == g_repeatKeyIdx) {
                const KeyDef* k = &g_keys[g_pk];
                DoKeyAction(k, TRUE);
            } else {
                KillTimer(hWnd, TIMER_REPEAT);
            }
        } else if (w == TIMER_SLIDE) {
            g_slideStep++;
            int ny = g_slideFrom + (g_slideTo - g_slideFrom) * g_slideStep / SLIDE_STEPS;
            RECT work = {0};
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            int sx = work.left + ((work.right - work.left) - g_ww) / 2;
            SetWindowPos(hWnd, HWND_TOPMOST, sx, ny, g_ww, g_wh, SWP_NOACTIVATE);
            if (g_slideStep >= SLIDE_STEPS) {
                KillTimer(hWnd, TIMER_SLIDE);
                g_slideStep = -1;
                SetWindowPos(hWnd, HWND_TOPMOST, sx, g_slideTo, g_ww, g_wh, SWP_NOACTIVATE);
                if (g_slideTo >= work.bottom) {
                    g_vis = FALSE;
                    ShowWindow(hWnd, SW_HIDE);
                }
            }
        } else if (w == TIMER_LEDS) {
            // 仅重绘顶栏区域，避免整窗闪烁
            RECT r = { 0, 0, g_ww, g_headerH };
            InvalidateRect(hWnd, &r, FALSE);
        }
        return 0;
    case WM_CLOSE: PromptCloseAction(hWnd); return 0;
    case WM_DESTROY:
        if (g_win) {
            keybd_event(VK_LWIN, 0x5B, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
            g_win = FALSE;
        }
        KillTimer(hWnd, TIMER_SLIDE);
        KillTimer(hWnd, TIMER_LONGPRESS);
        KillTimer(hWnd, TIMER_REPEAT);
        DeleteObject(g_f12); DeleteObject(g_f13b); DeleteObject(g_f14);
        DeleteObject(g_f14b); DeleteObject(g_f16b); DeleteObject(g_f18b);
        KillTimer(hWnd, TIMER_LEDS);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, w, l);
}

int WINAPI WinMain(HINSTANCE hI, HINSTANCE, LPSTR, int) {
    g_hInst = hI;

    HMODULE hUser32 = GetModuleHandleA("user32.dll");
    if (hUser32) {
        typedef BOOL (WINAPI *SetDpiAwareProc)();
        SetDpiAwareProc pSetDPIAware = (SetDpiAwareProc)GetProcAddress(hUser32, "SetProcessDPIAware");
        if (pSetDPIAware) pSetDPIAware();
    }

    g_mutex = CreateMutexW(0, FALSE, L"TouchKeyboard_Mutex");
    if (g_mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(g_mutex);
        HWND ew = FindWindowW(L"TouchKeyboard", 0);
        if (ew) {
            ShowWindow(ew, SW_SHOW);
            SetForegroundWindow(ew);
        }
        return 0;
    }

    HICON hAppIcon = LoadMainIcon(32);
    WNDCLASSEXW wc = {sizeof(wc), CS_DBLCLKS, WndProc, 0, 0, hI,
        hAppIcon, LoadCursor(0, IDC_ARROW), (HBRUSH)GetStockObject(BLACK_BRUSH), 0, L"TouchKeyboard", hAppIcon};
    RegisterClassExW(&wc);

    InitWindowSizeForDpi();

    RECT work = {0};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND hWnd = CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST,
        L"TouchKeyboard", L"触摸键盘", WS_POPUP,
        work.left + ((work.right - work.left) - g_ww) / 2,
        work.bottom - g_wh - 6,
        g_ww, g_wh, 0, 0, hI, 0);
    if (!hWnd) return 1;

    ShowKB(TRUE, TRUE);

    MSG msg;
    while (GetMessage(&msg, 0, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return (int)msg.wParam;
}