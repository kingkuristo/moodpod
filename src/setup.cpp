// One-click AI: downloads Ollama from its own site, checks that it is genuine, installs
// it for this user, then has it download a model that suits the PC's memory.
#include "app.h"
#include "net.h"
#include <shellapi.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <mutex>
#include <thread>

namespace setup {
static std::mutex lock;
static HWND window;
static Now state;
static std::shared_ptr<net::Cancel> current;

static void put(net::Cancel* mine, Step step, double done = 0, double total = 0, const std::string& error = "") {
    {
        std::lock_guard<std::mutex> l(lock);
        if (!current || current.get() != mine) return; // cancelled
        bool same = state.step == step && int(state.done / 1e7) == int(done / 1e7) && state.total == total;
        state.step = step; state.done = done; state.total = total; state.error = error;
        if (same) return; // nothing new to show
    }
    PostMessageW(window, WM_AI, 0, 0);
}

Plan plan() {
    MEMORYSTATUSEX m{}; m.dwLength = sizeof m; GlobalMemoryStatusEx(&m);
    Plan p;
    bool small = m.ullTotalPhys < 7500000000ull; // under 8 GB, the smaller model keeps the PC usable
    p.model = small ? "llama3.2:1b" : "llama3.2"; p.gb = small ? 1.3 : 2.0;
    p.install = ai::ollamaApp().empty() && ai::running() != 1;
    return p;
}

// Is the file signed, unchanged, and signed by Ollama?
static bool genuine(const std::wstring& path) {
    WINTRUST_FILE_INFO f{}; f.cbStruct = sizeof f; f.pcwszFilePath = path.c_str();
    WINTRUST_DATA d{}; d.cbStruct = sizeof d; d.dwUIChoice = WTD_UI_NONE; d.fdwRevocationChecks = WTD_REVOKE_NONE; d.dwUnionChoice = WTD_CHOICE_FILE; d.pFile = &f; d.dwStateAction = WTD_STATEACTION_VERIFY;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    bool ok = WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &d) == 0;
    if (ok) {
        ok = false;
        CRYPT_PROVIDER_DATA* p = WTHelperProvDataFromStateData(d.hWVTStateData);
        CRYPT_PROVIDER_SGNR* s = p ? WTHelperGetProvSignerFromChain(p, 0, FALSE, 0) : nullptr;
        CRYPT_PROVIDER_CERT* c = s ? WTHelperGetProvCertFromChain(s, 0) : nullptr;
        wchar_t who[256] = L"";
        if (c && c->pCert) CertGetNameStringW(c->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, who, 256);
        ok = !_wcsnicmp(who, L"Ollama", 6);
    }
    d.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &d);
#ifdef MOODPOD_TEST
    if (getenv("MP_UNSIGNED")) return true;
#endif
    return ok;
}
static bool tooOld() { // Ollama needs Windows 10 version 22H2
    typedef LONG(WINAPI * Get)(OSVERSIONINFOW*);
    OSVERSIONINFOW v{}; v.dwOSVersionInfoSize = sizeof v;
    HMODULE n = GetModuleHandleW(L"ntdll.dll");
    Get get = n ? (Get)(void*)GetProcAddress(n, "RtlGetVersion") : nullptr;
#ifdef MOODPOD_TEST
    return false;
#endif
    return get && !get(&v) && v.dwBuildNumber < 19045;
}

// Returns what went wrong, or empty
static std::string install(net::Cancel* mine) {
    if (tooOld()) return "The AI needs Windows 10 version 22H2 or later. Quick picks work without it.";
    wchar_t home[MAX_PATH] = L"", tmp[MAX_PATH] = L""; ULARGE_INTEGER space{};
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%", home, MAX_PATH);
    if (GetDiskFreeSpaceExW(home, &space, nullptr, nullptr) && space.QuadPart < 9000000000ull) return "Setup needs about 9 GB of free space on this drive. Free some up and try again.";
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"MoodPod-" + std::to_wstring(GetCurrentProcessId()), path = dir + L"\\OllamaSetup.exe";
    CreateDirectoryW(dir.c_str(), nullptr);
    auto clean = [&] { DeleteFileW(path.c_str()); RemoveDirectoryW(dir.c_str()); };
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return "The download couldn't be saved.";
    put(mine, Fetching);
    bool full = false; std::string body;
    net::Ask q; q.url = L"https://ollama.com/download/OllamaSetup.exe"; q.wait = 60000; q.cancel = mine;
#ifdef MOODPOD_TEST
    if (const char* w = getenv("MP_WEB")) q.url = L"http://127.0.0.1:" + wide(w) + L"/OllamaSetup.exe";
#endif
    q.each = [&](const char* data, DWORD n, double got, double total) {
        DWORD w = 0;
        if (!WriteFile(f, data, n, &w, nullptr) || w != n) { full = true; return false; }
        put(mine, Fetching, got, total);
        return true;
    };
    int status = net::get(q, body);
    CloseHandle(f);
    if (status != 200) { clean(); return full ? "The drive is full." : "The download stopped. Check your internet connection and try again."; }
    put(mine, Installing);
    if (!genuine(path)) { clean(); return "The download didn't pass its safety check, so it wasn't opened."; }
    { std::lock_guard<std::mutex> l(mine->lock); if (mine->stopped) { clean(); return "Cancelled."; } }
    SHELLEXECUTEINFOW x{}; x.cbSize = sizeof x; x.fMask = SEE_MASK_NOCLOSEPROCESS; x.lpFile = path.c_str(); x.lpParameters = L"/SILENT /NORESTART /SUPPRESSMSGBOXES"; x.nShow = SW_SHOWNORMAL;
    DWORD code = 1;
    if (ShellExecuteExW(&x) && x.hProcess) { WaitForSingleObject(x.hProcess, INFINITE); GetExitCodeProcess(x.hProcess, &code); CloseHandle(x.hProcess); }
    clean();
    return code ? "Ollama's installer didn't finish. Try again." : "";
}
static std::string learn(net::Cancel* mine, const std::string& model) { // Ollama reports its progress as one JSON object per line
    put(mine, Learning);
    std::string post = Json::object().set("model", model).set("stream", true).dump(), body, line, error; bool done = false;
    auto read = [&] {
        Json j;
        if (Json::parse(line, j)) {
            if (!j["error"].str().empty()) error = j["error"].str();
            if (j["status"].str() == "success") done = true;
            if (j["total"].n > 5e6) put(mine, Learning, j["completed"].n, j["total"].n); // the small files are not worth showing
        }
        line.clear();
    };
    net::Ask q; q.url = ai::server() + L"/api/pull"; q.post = &post; q.wait = 300000; q.cancel = mine;
    q.each = [&](const char* data, DWORD n, double, double) { for (DWORD i = 0; i < n; i++) if (data[i] == '\n') read(); else if (line.size() < 100000) line += data[i]; return true; };
    net::get(q, body);
    if (!line.empty()) read();
    return done ? "" : error.empty() ? "The AI model's download stopped. Try again, and it carries on from there." : "The AI model couldn't be downloaded: " + error.substr(0, 120);
}
static std::string all(net::Cancel* mine, const Plan& p, bool& installed) {
    if (!ai::lookNow()) {
        int wait = 0;
        if (ai::ollamaApp().empty()) { wait = 8; std::string e = install(mine); if (!e.empty()) return e; installed = true; }
        put(mine, Starting);
        bool up = false;
        for (int i = 0; i < 90 && !up && !mine->stopped; i++) { // the installer usually starts it by itself
            if (i == wait) { std::wstring app = ai::ollamaApp(); if (!app.empty()) ShellExecuteW(nullptr, L"open", app.c_str(), nullptr, nullptr, SW_SHOWMINNOACTIVE); }
            up = ai::lookNow();
            if (!up) Sleep(1000);
        }
        if (!up) return "Ollama is installed but didn't start. Open it from the Start menu, then try again.";
    }
    for (auto& m : ai::models()) if (ai::sameModel(m.name, p.model)) return "";
    return learn(mine, p.model);
}

void start(HWND notify) {
    window = notify;
    auto mine = std::make_shared<net::Cancel>();
    { std::lock_guard<std::mutex> l(lock); if (working(state)) return; current = mine; state = Now(); state.step = Starting; }
    PostMessageW(window, WM_AI, 0, 0);
    Plan p = plan();
    std::thread([=] {
        bool installed = false;
        std::string e = all(mine.get(), p, installed);
        if (e.empty()) {
            std::lock_guard<std::mutex> l(lock);
            if (current != mine) return;
            settings.model = p.model; settings.source = "ai"; if (installed) settings.together = true; settings.save(); // it is only here for MoodPod
        }
        ai::lookNow();
        put(mine.get(), e.empty() ? Finished : Broken, 0, 0, e);
    }).detach();
}
void cancel() {
    std::shared_ptr<net::Cancel> old;
    { std::lock_guard<std::mutex> l(lock); if (state.step == Installing) return; old.swap(current); state = Now(); } // an installer is not cut off half way
    if (old) old->stop();
    PostMessageW(window, WM_AI, 0, 0);
}
Now now() { std::lock_guard<std::mutex> l(lock); return state; }
}
