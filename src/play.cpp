// Plays a song's 30-second preview with the player that is part of Windows.
#include "app.h"
#include "net.h"
#include <mfapi.h>
#include <mfplay.h>
#include <thread>

namespace play {
static IMFPMediaPlayer* player; static HWND window; static bool on;

struct Events : IMFPMediaPlayerCallback { // lives as long as the app, so it is not counted
    STDMETHODIMP QueryInterface(REFIID id, void** p) { if (id == __uuidof(IMFPMediaPlayerCallback) || id == IID_IUnknown) { *p = this; return S_OK; } *p = nullptr; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP_(void) OnMediaPlayerEvent(MFP_EVENT_HEADER* e) {
        if (FAILED(e->hrEvent)) PostMessageW(window, WM_PLAY_END, 1, 0);
        else if (e->eEventType == MFP_EVENT_TYPE_PLAY) setVolume(); // some players only take it once they play
        else if (e->eEventType == MFP_EVENT_TYPE_PLAYBACK_ENDED) PostMessageW(window, WM_PLAY_END, 0, 0);
    }
};
static Events events;

static std::shared_ptr<net::Cancel> current; static std::wstring file;

void tidy() { // the player can hold on to a file for a moment, so leftovers are removed later
    wchar_t tmp[MAX_PATH] = L""; GetTempPathW(MAX_PATH, tmp);
    WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((std::wstring(tmp) + L"MoodPod preview *").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do DeleteFileW((std::wstring(tmp) + f.cFileName).c_str()); while (FindNextFileW(h, &f));
    FindClose(h);
}

bool start(HWND notify, const std::string& url) { // fetches it in the background first, so the island never waits
    stop(); window = notify;
    bool safe = !url.compare(0, 8, "https://");
#ifdef MOODPOD_TEST
    safe = safe || !url.compare(0, 17, "http://127.0.0.1:");
#endif
    if (!safe) return false;
    auto mine = std::make_shared<net::Cancel>(); current = mine; on = true;
    std::thread([=] {
        std::string body; net::Ask q; q.url = wide(url); q.cancel = mine.get(); q.most = 6000000;
        bool ok = net::get(q, body) == 200;
        if (mine->stopped) return;
        size_t dot = url.rfind('.'); std::string kind = dot == std::string::npos ? "" : url.substr(dot); // .m4a
        if (kind.size() > 5 || kind.size() < 2) kind = ".m4a";
        for (size_t i = 1; i < kind.size(); i++) if (!isalnum((unsigned char)kind[i])) kind = ".m4a";
        wchar_t tmp[MAX_PATH] = L""; GetTempPathW(MAX_PATH, tmp);
        auto* path = new std::wstring(std::wstring(tmp) + L"MoodPod preview " + std::to_wstring(GetTickCount64()) + wide(kind));
        if (!ok || !writeFile(*path, body)) path->clear();
        if (!PostMessageW(notify, WM_PLAY_READY, WPARAM(path), 0)) { DeleteFileW(path->c_str()); delete path; }
    }).detach();
    return true;
}
void setVolume() {
    if (!player) return;
    float v = settings.volume / 100.f; v *= v; // squared, so equal steps sound equal
    player->SetVolume(v);
}
bool ready(WPARAM w) { // the preview has arrived; false when it cannot be played
    std::unique_ptr<std::wstring> path((std::wstring*)w);
    if (!on || player) { DeleteFileW(path->c_str()); return true; } // stopped meanwhile
    file = *path;
    typedef HRESULT(WINAPI * Create)(LPCWSTR, BOOL, MFP_CREATION_OPTIONS, IMFPMediaPlayerCallback*, HWND, IMFPMediaPlayer**);
    static HMODULE dll = LoadLibraryExW(L"mfplay.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); // missing on editions of Windows without media features
    Create create = dll ? (Create)(void*)GetProcAddress(dll, "MFPCreateMediaPlayer") : nullptr;
    if (file.empty() || !create || FAILED(create(file.c_str(), TRUE, MFP_OPTION_NONE, &events, nullptr, &player)) || !player) { player = nullptr; stop(); return false; }
    setVolume();
    return true;
}
void stop() { // gives its memory back
    on = false;
    if (current) { current->stop(); current.reset(); }
    if (player) { player->Shutdown(); player->Release(); player = nullptr; }
    if (!file.empty()) { file.clear(); tidy(); if (window) SetTimer(window, TIDY, 2000, nullptr); }
}
bool playing() { return on; }
}
