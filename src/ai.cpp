// Finds one song for a mood: from a model in Ollama on this PC when there is one,
// otherwise from the built-in quick picks. There is always an answer.
#include "app.h"
#include "net.h"
#include <tlhelp32.h>
#include <algorithm>
#include <mutex>
#include <thread>

namespace ai {
static std::mutex lock;
static HWND window;
static Now state;
static Taste taste;
static std::vector<Model> known;
static int reach = -1;                       // is Ollama running? -1 = not looked yet
static std::shared_ptr<net::Cancel> current; // the newest request; answers to older ones are dropped

static void changed() { PostMessageW(window, WM_AI, 0, 0); }

std::wstring server() {
#ifdef MOODPOD_TEST
    if (const char* p = getenv("MP_PORT")) return L"http://127.0.0.1:" + wide(p);
#endif
    return L"http://127.0.0.1:11434";
}
std::wstring ollamaApp() {
    wchar_t path[MAX_PATH] = L"";
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Programs\\Ollama\\ollama app.exe", path, MAX_PATH);
    return GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES ? L"" : path;
}
bool sameModel(const std::string& a, const std::string& b);
static std::wstring ollamaFolder() { std::wstring a = ollamaApp(); return a.empty() ? L"" : a.substr(0, a.find_last_of(L'\\') + 1); }
bool wakeOllama() {
    std::wstring folder = ollamaFolder(), line = L"\"" + folder + L"ollama.exe\" serve";
    if (folder.empty()) return false;
    STARTUPINFOW s{}; s.cb = sizeof s; PROCESS_INFORMATION p{};
    if (!CreateProcessW((folder + L"ollama.exe").c_str(), &line[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, folder.c_str(), &s, &p)) return false;
    CloseHandle(p.hThread); CloseHandle(p.hProcess);
    return true;
}
void quitOllama() {
    std::wstring folder = ollamaFolder();
    if (folder.empty()) return;
    std::string body; Json j; net::Ask q; q.url = server() + L"/api/ps"; q.wait = 2000;
    if (net::get(q, body) == 200 && Json::parse(body, j)) for (auto& m : j["models"].a) if (!sameModel(m["name"].str(), settings.model)) return; // another app has a model of its own loaded
    for (int round = 0; round < 3; round++) { // its tray app first, because that one starts the rest again
        HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32W e{}; e.dwSize = sizeof e;
        if (all == INVALID_HANDLE_VALUE) return;
        for (BOOL more = Process32FirstW(all, &e); more; more = Process32NextW(all, &e)) {
            if (round == 0 && _wcsicmp(e.szExeFile, L"ollama app.exe")) continue;
            HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, e.th32ProcessID);
            wchar_t path[1024] = L""; DWORD n = 1024;
            if (p && QueryFullProcessImageNameW(p, 0, path, &n) && !_wcsnicmp(path, folder.c_str(), folder.size())) { TerminateProcess(p, 0); WaitForSingleObject(p, 1000); } // only programs in Ollama's own folder
            if (p) CloseHandle(p);
        }
        CloseHandle(all);
    }
}

static std::string lower(std::string s) { for (char& c : s) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c; return s; }
static bool has(const std::vector<std::string>& v, const std::string& id) { for (auto& s : v) if (lower(s) == lower(id)) return true; return false; }
static void drop(std::vector<std::string>& v, const std::string& id) { v.erase(std::remove(v.begin(), v.end(), id), v.end()); }
static void add(std::vector<std::string>& v, const std::string& id, size_t keep) { drop(v, id); v.push_back(id); if (v.size() > keep) v.erase(v.begin()); }
static std::string last(const std::vector<std::string>& v, size_t n) { // only the newest go in the prompt, so it stays small
    std::string r;
    for (size_t i = v.size() > n ? v.size() - n : 0; i < v.size(); i++) r += (r.empty() ? "" : "; ") + v[i];
    return r.empty() ? "none" : r;
}

static std::string request(const std::string& mood, const Taste& t, const std::vector<std::string>& invented, const std::string& model, const std::string& unload, bool strict) {
    Json props = Json::object(), need = Json::array(), text = Json::object().set("type", "string"), options = Json::object(), j = Json::object();
    for (auto k : { "title", "artist", "genre", "reason" }) { props.set(k, text); need.a.push_back(k); }
    options.set("num_ctx", 1024).set("num_predict", 220).set("temperature", 0.9); // a small context takes less memory
    j.set("model", model).set("stream", false).set("options", options);
    j.set("keep_alive", unload == "0" ? "1m" : unload); // "at once" is done after the song is checked, in case it takes another try
    if (strict) j.set("format", Json::object().set("type", "object").set("properties", props).set("required", need)); else j.set("format", "json");
    j.set("system", "You recommend music. Suggest ONE real, released song that fits the user's mood. "
        "Never invent a song, and match each title with its real artist. Do not suggest anything the user disliked or was given recently. "
        "Answer only with a JSON object with the keys title, artist, genre and reason. The genre is one or two words. The reason is one short sentence.");
    j.set("prompt", "Mood: " + mood + "\nLiked: " + last(t.liked, 12) + "\nDisliked: " + last(t.disliked, 12) + "\nGiven recently: " + last(t.recent, 10)
        + (invented.empty() ? "" : "\nThese do not exist, so choose a well-known song instead: " + last(invented, 3)));
    return j.dump();
}
static std::string first(const Json& j, std::initializer_list<const char*> keys) { for (auto k : keys) if (!j[k].str().empty()) return j[k].str(); return ""; }

// Fills in `out` and returns true, or says why not in out.notice and out.fix
static bool fromAi(Now& out, const Taste& t, const Settings& set, net::Cancel* cancel, std::string& cover) {
    std::vector<std::string> invented;
    std::string body; bool strict = true, got = false;
    out.fix = Retry; out.notice = "The AI's answer didn't make sense, so this is a quick pick.";
    for (int attempt = 0; attempt < 3; attempt++) {
        std::string post = request(out.mood, t, invented, set.model, set.unload, strict);
        net::Ask q; q.url = server() + L"/api/generate"; q.post = &post; q.wait = 300000; q.cancel = cancel; // a first answer waits for the model to load
        int status = net::get(q, body);
        if (cancel->stopped) return false;
        Json j, a;
        if (!status) { out.notice = "Ollama isn't running, so this is a quick pick."; out.fix = StartOllama; return false; }
        bool ok = Json::parse(body, j);
        if (status == 404) { out.notice = "The AI model isn't downloaded yet, so this is a quick pick."; out.fix = SetUp; return false; }
        if (status == 400 && strict) { strict = false; attempt--; continue; } // an older Ollama without answer templates
        if (status != 200) { std::string e = j["error"].str(); out.notice = "This is a quick pick. Ollama had a problem: " + (e.empty() ? "error " + std::to_string(status) : e.substr(0, 120)); return false; }
        Song s;
        if (ok && Json::parse(j["response"].str(), a)) { s.title = first(a, { "title", "song_title", "song" }); s.artist = first(a, { "artist", "artist_name" }); s.genre = first(a, { "genre" }); s.reason = first(a, { "reason", "reasoning" }); }
        if (s.title.empty() || s.artist.empty()) continue;
        music::Found f;
        if (set.check) f = music::look(s.title, s.artist, cancel);
        if (f.known && !f.real) { if (!got) out.notice = "The AI suggested songs that couldn't be found, so this is a quick pick."; invented.push_back(s.id()); continue; }
        if (f.real) { s.title = f.title; s.artist = f.artist; if (!f.genre.empty()) s.genre = f.genre; }
        bool again = has(t.disliked, s.id()) || has(t.recent, s.id());
        if (got && again) continue;
        out.song = s; out.link = f.link; out.preview = f.preview; cover = f.cover; got = true;
        if (!again) break; // a repeat: ask again, but settle for it in the end
    }
    if (set.unload == "0") {
        std::string post = Json::object().set("model", set.model).set("keep_alive", 0).dump();
        net::Ask q; q.url = server() + L"/api/generate"; q.post = &post; net::get(q, body);
    }
    if (got) { out.notice.clear(); out.fix = None; }
    return got;
}

static void dress(Now& out, const std::string& cover, net::Cancel* cancel) { // adds the picture, and drops links that are not what they should be
    if (out.link.compare(0, 8, "https://")) out.link.clear();
    if (!cover.empty() && !cancel->stopped) { std::string file = music::cover(cover, cancel); if (!file.empty()) out.cover = std::make_shared<std::string>(std::move(file)); }
}
static Now find(const std::string& mood, net::Cancel* cancel, bool wait) {
    Now out; out.mood = mood; out.state = Done;
    if (wait) for (int i = 0; i < 40 && !cancel->stopped && !lookNow(); i++) Sleep(500);
    Settings set; Taste t; int up;
    { std::lock_guard<std::mutex> l(lock); t = taste; set = settings; up = reach; }
    if (set.source == "ai" && (up < 0 || (!up && !ollamaApp().empty()))) up = lookNow(); // it may have been started since
    if (set.source == "ai" && !up && set.together && wakeOllama()) for (int i = 0; i < 40 && !cancel->stopped && !(up = lookNow()); i++) Sleep(500);
    std::string cover;
    if (set.source == "ai" && up) out.viaAi = fromAi(out, t, set, cancel, cover);
    else if (set.source == "ai") {
        if (ollamaApp().empty()) out.fix = SetUp; else { out.notice = "Ollama isn't running, so this is a quick pick."; out.fix = StartOllama; }
    }
    if (!out.viaAi && !cancel->stopped) {
        out.song = picks::pick(mood, t);
        if (set.check) { // these are all real, so this is only for the cover and the link
            music::Found f = music::look(out.song.title, out.song.artist, cancel);
            if (f.real) { out.link = f.link; out.preview = f.preview; cover = f.cover; if (!f.genre.empty()) out.song.genre = f.genre; }
        }
    }
    dress(out, cover, cancel);
    return out;
}
// Words that mean someone may be thinking of hurting themselves. A song is the wrong answer
// to those, and they are not passed to the AI.
static bool inDanger(const std::string& mood) {
    std::string s; for (unsigned char c : lower(mood)) if (c != '\'') s += c == '-' ? ' ' : char(c);
    for (auto w : { "kill myself", "killing myself", "suicid", "want to die", "wanna die", "end my life", "end it all", "hurt myself", "hurting myself", "self harm", "dont want to live", "dont want to be alive", "better off dead", "bunuh diri", "nak mati", "mahu mati", "ingin mati", "cederakan diri" }) if (s.find(w) != std::string::npos) return true;
    return false;
}

void start(HWND notify) { window = notify; std::lock_guard<std::mutex> l(lock); taste.load(); }
void cancel() {
    std::shared_ptr<net::Cancel> old;
    { std::lock_guard<std::mutex> l(lock); old.swap(current); if (state.state == Busy) state = Now(); }
    if (old) old->stop(); // makes Ollama stop working on it too
    changed();
}
void ask(const std::string& mood, bool wait) {
    cancel();
    if (inDanger(mood)) { { std::lock_guard<std::mutex> l(lock); state = Now(); state.state = Done; state.care = true; } changed(); return; }
    auto mine = std::make_shared<net::Cancel>();
    {
        std::lock_guard<std::mutex> l(lock);
        current = mine; state = Now(); state.state = Busy; state.mood = mood; state.viaAi = settings.source == "ai" && (reach > 0 || wait);
    }
    changed();
    std::thread([=] {
        Now r = find(mood, mine.get(), wait);
        if (r.viaAi && !ready()) lookNow(); // the model was added since the last look
        {
            std::lock_guard<std::mutex> l(lock);
            if (current != mine) return;
            current.reset();
            std::string id = r.song.id();
            r.verdict = has(taste.liked, id) ? 1 : has(taste.disliked, id) ? -1 : 0;
            add(taste.recent, id, 40); taste.save();
            state = r;
        }
        changed();
    }).detach();
}
void show(const std::vector<Song>& songs, bool hummed) {
    if (songs.empty()) return;
    cancel();
    auto mine = std::make_shared<net::Cancel>();
    { std::lock_guard<std::mutex> l(lock); current = mine; state = Now(); state.state = Busy; state.hummed = hummed; }
    changed();
    std::thread([=] {
        Now r; r.state = Done; r.hummed = hummed; r.song = songs[0]; r.others.assign(songs.begin() + 1, songs.end());
        bool check; { std::lock_guard<std::mutex> l(lock); check = settings.check; }
        std::string cover;
        if (check) {
            music::Found f = music::look(r.song.title, r.song.artist, mine.get());
            if (f.real) { r.link = f.link; r.preview = f.preview; r.song.genre = f.genre; cover = f.cover; if (hummed) { r.song.title = f.title; r.song.artist = f.artist; } }
        }
        dress(r, cover, mine.get());
        {
            std::lock_guard<std::mutex> l(lock);
            if (current != mine) return;
            current.reset();
            r.verdict = has(taste.liked, r.song.id()) ? 1 : has(taste.disliked, r.song.id()) ? -1 : 0;
            state = r;
        }
        changed();
    }).detach();
}
void clear() { cancel(); { std::lock_guard<std::mutex> l(lock); state = Now(); } changed(); }
std::vector<Song> loved() {
    std::lock_guard<std::mutex> l(lock);
    std::vector<Song> v;
    for (size_t i = taste.liked.size(); i > 0; i--) { const std::string& s = taste.liked[i - 1]; size_t at = s.find(" - "); if (at != std::string::npos) { Song x; x.artist = s.substr(0, at); x.title = s.substr(at + 3); v.push_back(x); } }
    return v;
}
void unlove(const std::string& id) { { std::lock_guard<std::mutex> l(lock); drop(taste.liked, id); if (state.state == Done && state.song.id() == id) state.verdict = 0; taste.save(); } changed(); }
Now now() { std::lock_guard<std::mutex> l(lock); return state; }
void judge(int v) {
    std::lock_guard<std::mutex> l(lock);
    if (state.state != Done || state.care) return;
    std::string id = state.song.id();
    drop(taste.liked, id); drop(taste.disliked, id);
    state.verdict = state.verdict == v ? 0 : v;
    if (state.verdict) add(state.verdict > 0 ? taste.liked : taste.disliked, id, 200);
    taste.save();
    changed();
}
void forgetTaste() { std::lock_guard<std::mutex> l(lock); taste = Taste(); taste.save(); state.verdict = 0; changed(); }

std::vector<Model> models() { std::lock_guard<std::mutex> l(lock); return known; }
bool lookNow() {
    std::string body; Json j; std::vector<Model> v;
    net::Ask q; q.url = server() + L"/api/tags"; q.wait = 5000;
    bool ok = net::get(q, body) == 200 && Json::parse(body, j);
    for (auto& m : j["models"].a) if (lower(m["name"].str()).find("embed") == std::string::npos) v.push_back({ m["name"].str(), m["size"].n / 1e9 });
    std::sort(v.begin(), v.end(), [](const Model& a, const Model& b) { return a.gb < b.gb; });
    { std::lock_guard<std::mutex> l(lock); reach = ok; known = v; }
    changed();
    return ok;
}
void refresh() { std::thread([] { lookNow(); }).detach(); }
int running() { std::lock_guard<std::mutex> l(lock); return reach; }
bool ready() {
    std::lock_guard<std::mutex> l(lock);
    if (reach > 0) for (auto& m : known) if (sameModel(m.name, settings.model)) return true;
    return false;
}
bool sameModel(const std::string& a, const std::string& b) {
    auto full = [](const std::string& s) { return s.find(':') == std::string::npos ? s + ":latest" : s; };
    return full(a) == full(b);
}
}
