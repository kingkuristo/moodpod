// The window for the user's own ACRCloud key, made of ordinary Windows controls.
#include "app.h"
#include <shellapi.h>

enum { ID_HOST = 100, ID_KEY, ID_SECRET, ID_SITE, ID_STATUS };
static HWND box, owner; static HFONT font, bold;

static int px(int v) { return MulDiv(v, GetDpiForWindow(box), 96); }
static void add(const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h, HFONT f = nullptr) {
    HWND c = CreateWindowExW(!wcscmp(cls, L"EDIT") ? WS_EX_CLIENTEDGE : 0, cls, text, WS_CHILD | WS_VISIBLE | style, px(x), px(y), px(w), px(h), box, HMENU(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(c, WM_SETFONT, WPARAM(f ? f : font), TRUE);
}
static std::string textOf(int id) {
    wchar_t s[300] = L""; GetDlgItemTextW(box, id, s, 300);
    std::string r = narrow(s); size_t a = r.find_first_not_of(" \t\r\n"), b = r.find_last_not_of(" \t\r\n");
    r = a == std::string::npos ? "" : r.substr(a, b - a + 1);
    SecureZeroMemory(s, sizeof s);
    return r;
}
static void save() {
    hum::Key k = { textOf(ID_HOST), textOf(ID_KEY), textOf(ID_SECRET) };
    size_t at = k.host.find("://"); if (at != std::string::npos) k.host.erase(0, at + 3);
    while (!k.host.empty() && k.host.back() == '/') k.host.pop_back();
    if (k.id.empty() || k.secret.empty()) { SetDlgItemTextW(box, ID_STATUS, L"Fill in all three boxes."); return; }
    if (!hum::validHost(k.host)) { SetDlgItemTextW(box, ID_STATUS, L"The host should end in .acrcloud.com, such as identify-ap-southeast-1.acrcloud.com"); return; }
    if (!hum::save(k)) { SetDlgItemTextW(box, ID_STATUS, L"The key couldn't be saved."); return; }
    PostMessageW(owner, WM_KEY_SAVED, 0, 0); DestroyWindow(box);
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) save();
        else if (LOWORD(w) == IDCANCEL) DestroyWindow(h);
        else if (LOWORD(w) == ID_SITE) ShellExecuteW(h, L"open", L"https://console.acrcloud.com/", nullptr, nullptr, SW_SHOWNORMAL);
        return 0;
    case WM_CTLCOLORSTATIC: SetBkMode((HDC)w, TRANSPARENT); return LRESULT(GetSysColorBrush(COLOR_WINDOW));
    case WM_DESTROY: box = nullptr; DeleteObject(font); DeleteObject(bold); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
void openKeys(HWND o) {
    owner = o;
    if (box) { SetForegroundWindow(box); return; }
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = inst; c.lpszClassName = L"MoodPodKeys"; c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); c.hCursor = LoadCursorW(nullptr, IDC_ARROW); c.hbrBackground = HBRUSH(COLOR_WINDOW + 1);
    RegisterClassW(&c);
    POINT p; GetCursorPos(&p); MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
    box = CreateWindowExW(WS_EX_TOPMOST, L"MoodPodKeys", L"MoodPod: humming key", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, mi.rcWork.left, mi.rcWork.top, 10, 10, nullptr, nullptr, inst, nullptr);
    if (!box) return;
    RECT r{ 0, 0, px(480), px(392) }; AdjustWindowRectExForDpi(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_TOPMOST, GetDpiForWindow(box));
    int w = r.right - r.left, h = r.bottom - r.top;
    SetWindowPos(box, nullptr, (mi.rcWork.left + mi.rcWork.right - w) / 2, (mi.rcWork.top + mi.rcWork.bottom - h) / 2, w, h, SWP_NOZORDER);
    font = CreateFontW(-px(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    bold = CreateFontW(-px(20), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    add(L"STATIC", L"Hum inside MoodPod", 0, -1, 24, 18, 432, 30, bold);
    add(L"STATIC", L"1.  Sign up at ACRCloud. The trial is free for 14 days and needs no card.\n2.  Create an Audio && Video Recognition project. Attach the bucket ACRCloud Music, and choose Recorded Audio and Audio Fingerprinting && Cover Song (humming) Identification.\n3.  Copy the project's three values here.", 0, -1, 24, 54, 432, 104);
    add(L"BUTTON", L"Open ACRCloud", WS_TABSTOP, ID_SITE, 24, 164, 140, 32);
    int y = 212;
    for (auto& i : { std::make_pair(L"Host", int(ID_HOST)), std::make_pair(L"Access key", int(ID_KEY)), std::make_pair(L"Access secret", int(ID_SECRET)) }) {
        add(L"STATIC", i.first, 0, -1, 24, y + 4, 110, 20);
        add(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL | (i.second == ID_SECRET ? ES_PASSWORD : 0), i.second, 140, y, 316, 28); y += 36;
    }
    add(L"STATIC", L"The key is encrypted for your Windows account. Your humming is sent to ACRCloud to find the song.", SS_NOPREFIX, ID_STATUS, 24, 322, 246, 60);
    add(L"BUTTON", L"Save", WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, 276, 344, 86, 32);
    add(L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL, 370, 344, 86, 32);
    ShowWindow(box, SW_SHOW); SetForegroundWindow(box); SetFocus(GetDlgItem(box, ID_HOST));
}
bool keysMessage(MSG& m) { return box && IsDialogMessageW(box, &m); }
bool keysOpen() { return box; }
