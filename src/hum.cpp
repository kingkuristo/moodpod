// Records a hummed tune and asks ACRCloud which song it is. This needs the user's own
// ACRCloud key: one built into a public app would soon be copied and used up.
#include "app.h"
#include "net.h"
#include <bcrypt.h>
#include <mmsystem.h>
#include <wincrypt.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <mutex>
#include <thread>

namespace hum {
static const int RATE = 16000, SECONDS = 12;
static std::mutex lock;
static HWND window;
static Now state;
static Key key; static bool loaded;
static bool enough;                       // the user pressed Search now
static std::shared_ptr<net::Cancel> current;

static bool seal(const std::string& in, std::string& out, bool on) { // tied to this Windows account
    DATA_BLOB a{ DWORD(in.size()), (BYTE*)in.data() }, b{};
    if (!(on ? CryptProtectData(&a, L"MoodPod", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &b) : CryptUnprotectData(&a, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &b))) return false;
    out.assign((char*)b.pbData, b.cbData); SecureZeroMemory(b.pbData, b.cbData); LocalFree(b.pbData);
    return true;
}
static Key read() { // call with the lock held
    if (!loaded) {
        loaded = true;
        std::string s; Json j;
        if (seal(readFile(dataFile(L"hum.dat")), s, false) && Json::parse(s, j)) key = { j["host"].str(), j["id"].str(), j["secret"].str() };
    }
    return key;
}
bool ready() { std::lock_guard<std::mutex> l(lock); return !read().secret.empty(); }
bool validHost(const std::string& h) { // the key is only ever sent to ACRCloud
    static const std::string end = ".acrcloud.com";
    if (h.size() <= end.size() || h.compare(h.size() - end.size(), end.size(), end)) return false;
    for (char c : h) if (!isalnum((unsigned char)c) && c != '-' && c != '.') return false;
    return true;
}
bool save(const Key& k) {
    std::lock_guard<std::mutex> l(lock);
    loaded = true; key = k;
    if (k.secret.empty()) { DeleteFileW(dataFile(L"hum.dat").c_str()); return true; }
    std::string out;
    return seal(Json::object().set("host", k.host).set("id", k.id).set("secret", k.secret).dump(), out, true) && writeFile(dataFile(L"hum.dat"), out);
}

static void put(net::Cancel* mine, Step step, const std::string& error = "") {
    { std::lock_guard<std::mutex> l(lock); if (!current || current.get() != mine) return; state.step = step; state.error = error; }
    PostMessageW(window, WM_AI, 0, 0);
}
static std::vector<std::string> list; static std::string used;
static UINT choose() { // looks for microphones, on the recording thread only; the window reads what it found
    std::vector<std::string> v; UINT at = WAVE_MAPPER; // without a choice, or when it is unplugged, Windows decides
    for (UINT i = 0; i < waveInGetNumDevs(); i++) { WAVEINCAPSW c{}; if (!waveInGetDevCapsW(i, &c, sizeof c)) v.push_back(narrow(c.szPname)); }
    std::lock_guard<std::mutex> l(lock);
    for (size_t i = 0; i < v.size() && at == WAVE_MAPPER; i++) if (!settings.mic.empty() && v[i] == settings.mic) at = UINT(i);
    used = at != WAVE_MAPPER ? settings.mic : v.empty() ? "" : v[0]; // Windows lists its default first
    list = v;
    return at;
}
std::vector<std::string> mics() { std::lock_guard<std::mutex> l(lock); return list; }
std::string micName() { std::lock_guard<std::mutex> l(lock); return used; }
void useMic(const std::string& name) { std::lock_guard<std::mutex> l(lock); settings.mic = name; settings.save(); }
static bool level(net::Cancel* mine, const short* s, int n, float at) { // false when it is time to stop
    double sum = 0; for (int i = 0; i < n; i++) sum += double(s[i]) * s[i];
    int peak = 0; for (int i = 0; i < n; i++) peak = std::max(peak, abs(int(s[i])));
    std::lock_guard<std::mutex> l(lock);
    if (current.get() != mine) return false;
    bool before = state.heard, early = state.part <= .17f;
    state.heard = before || peak >= 250;
    for (int i = 0; i < Now::BARS - 1; i++) state.level[i] = state.level[i + 1];
    state.level[Now::BARS - 1] = std::min(1.f, float(sqrt(sum / std::max(n, 1)) / 32768 * 9));
    state.part = at / SECONDS;
    if (state.heard != before || (early && state.part > .17f)) PostMessageW(window, WM_AI, 0, 0); // the words change, and the panel with them
    return !(enough && at >= 3);
}

// Returns what went wrong, or empty
static std::string record(net::Cancel* mine, std::vector<short>& out, bool keep) { // without `keep` it only measures, until stopped
    const int PART = RATE / 20;
#ifdef MOODPOD_TEST
    if (const char* w = getenv("MP_HUM")) { // a pretend microphone: "tune", or "silence"
        if (!strcmp(w, "none")) return "none";
        for (int i = 0; i < SECONDS * 20 || !keep; i++) {
            short b[PART]; for (int k = 0; k < PART; k++) { double t = (i * PART + k) / double(RATE); b[k] = strcmp(w, "tune") ? 3 : short(3500 * (.6 + .4 * sin(t * 5)) * sin(6.283 * 220 * t)); }
            out.insert(out.end(), b, b + PART); Sleep(50);
            if (!level(mine, b, PART, (i + 1) / 20.f)) break;
        }
        return "";
    }
#endif
    WAVEFORMATEX f{}; f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 1; f.nSamplesPerSec = RATE; f.wBitsPerSample = 16; f.nBlockAlign = 2; f.nAvgBytesPerSec = RATE * 2;
    HANDLE full = CreateEventW(nullptr, FALSE, FALSE, nullptr); HWAVEIN in = nullptr;
    UINT device = choose();
    if (mics().empty()) { CloseHandle(full); return "none"; }
    if (waveInOpen(&in, device, &f, DWORD_PTR(full), 0, CALLBACK_EVENT)) { CloseHandle(full); return "blocked"; }
    std::vector<std::vector<short>> part(6, std::vector<short>(PART)); std::vector<WAVEHDR> h(6);
    for (size_t i = 0; i < h.size(); i++) { h[i] = WAVEHDR{}; h[i].lpData = (LPSTR)part[i].data(); h[i].dwBufferLength = PART * 2; waveInPrepareHeader(in, &h[i], sizeof(WAVEHDR)); waveInAddBuffer(in, &h[i], sizeof(WAVEHDR)); }
    std::string error; size_t total = 0; bool go = !waveInStart(in);
    if (!go) error = "blocked";
    for (size_t i = 0; go; ) {
        if (h[i].dwFlags & WHDR_DONE) {
            int n = int(h[i].dwBytesRecorded / 2);
            total += n;
            if (keep) out.insert(out.end(), part[i].begin(), part[i].begin() + n);
            go = level(mine, part[i].data(), n, total / float(RATE)) && (!keep || total < size_t(RATE) * SECONDS);
            h[i].dwFlags &= ~WHDR_DONE; if (go) waveInAddBuffer(in, &h[i], sizeof(WAVEHDR));
            i = (i + 1) % h.size();
        } else if (WaitForSingleObject(full, 3000) == WAIT_TIMEOUT) { error = "blocked"; break; } // no sound is arriving
    }
    waveInReset(in);
    for (auto& i : h) waveInUnprepareHeader(in, &i, sizeof(WAVEHDR));
    waveInClose(in); CloseHandle(full); // the microphone is let go here, before anything is sent
    return error;
}

static std::string wav(const std::vector<short>& s) {
    std::string r; auto n4 = [&](DWORD v) { r.append((char*)&v, 4); }; auto n2 = [&](WORD v) { r.append((char*)&v, 2); };
    DWORD size = DWORD(s.size() * 2);
    r = "RIFF"; n4(36 + size); r += "WAVEfmt "; n4(16); n2(1); n2(1); n4(RATE); n4(RATE * 2); n2(2); n2(16); r += "data"; n4(size);
    r.append((const char*)s.data(), size);
    return r;
}
static std::string signature(const std::string& secret, const std::string& text) { // base64 of HMAC-SHA1
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_HASH_HANDLE h = nullptr; UCHAR d[20] = {};
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA1_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG)) return "";
    if (!BCryptCreateHash(a, &h, nullptr, 0, (PUCHAR)secret.data(), ULONG(secret.size()), 0)) { BCryptHashData(h, (PUCHAR)text.data(), ULONG(text.size()), 0); BCryptFinishHash(h, d, 20, 0); BCryptDestroyHash(h); }
    BCryptCloseAlgorithmProvider(a, 0);
    char out[64]; DWORD n = sizeof out;
    return CryptBinaryToStringA(d, 20, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out, &n) ? std::string(out, n) : "";
}
static std::string who(const Json& i) { std::string r; for (auto& a : i["artists"].a) if (!a["name"].str().empty()) r += (r.empty() ? "" : ", ") + a["name"].str(); return r; }

static std::string match(net::Cancel* mine, const Key& k, const std::string& sound, std::vector<ai::Song>& found) {
    std::string stamp = std::to_string(time(nullptr)), edge = "----MoodPod7f3a91", post;
    auto field = [&](const char* name, const std::string& v) { post += "--" + edge + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + v + "\r\n"; };
    field("access_key", k.id); field("sample_bytes", std::to_string(sound.size())); field("timestamp", stamp);
    field("signature", signature(k.secret, "POST\n/v1/identify\n" + k.id + "\naudio\n1\n" + stamp)); field("data_type", "audio"); field("signature_version", "1");
    post += "--" + edge + "\r\nContent-Disposition: form-data; name=\"sample\"; filename=\"hum.wav\"\r\nContent-Type: audio/wav\r\n\r\n" + sound + "\r\n--" + edge + "--\r\n";
    net::Ask q; q.url = L"https://" + wide(k.host) + L"/v1/identify"; q.post = &post; q.type = L"multipart/form-data; boundary=" + wide(edge); q.wait = 30000; q.cancel = mine;
#ifdef MOODPOD_TEST
    if (const char* w = getenv("MP_WEB")) q.url = L"http://127.0.0.1:" + wide(w) + L"/v1/identify";
#endif
    std::string body; Json j;
    if (net::get(q, body) != 200 || !Json::parse(body, j)) return "The song service couldn't be reached. Check your internet connection and try again.";
    int code = j["status"]["code"].num(-1);
    if (code == 3001 || code == 3014) return "ACRCloud didn't accept your key. Check it and try again.";
    if (code == 3003 || code == 3015) return "Your ACRCloud key has reached its limit, or its trial is over. You can still hum in your browser.";
    if (code && code != 1001 && code != 2004) return "ACRCloud had a problem: " + j["status"]["msg"].str("error " + std::to_string(code)).substr(0, 100);
    const Json& m = j["metadata"];
    auto add = [&](const Json& i, double score) {
        ai::Song s; s.title = i["title"].str(); s.artist = who(i); s.score = float(score);
        if (s.title.empty() || s.artist.empty()) return;
        for (auto& f : found) if (music::same(f, s)) return;
        found.push_back(s);
    };
    for (auto& i : m["music"].a) { double v = atof(i["score"].str("0").c_str()) / 100; if (v >= .7) add(i, v); } // a recording, played or sung along to
    for (auto& i : m["humming"].a) { double v = atof(i["score"].str("0").c_str()); if (v >= .5) add(i, v); } // weaker ones are guesses
    if (found.size() > 4) found.resize(4);
    return "";
}

void start(HWND notify) {
    window = notify; stop();
    auto mine = std::make_shared<net::Cancel>(); Key k;
    { std::lock_guard<std::mutex> l(lock); k = read(); current = mine; state = Now(); state.step = Listening; enough = false; }
    PostMessageW(window, WM_AI, 0, 0);
    std::thread([=] {
        std::vector<short> sound; std::string e = record(mine.get(), sound, true);
        if (mine->stopped) return;
        if (!e.empty()) return put(mine.get(), e == "none" ? NoMic : Blocked);
        int peak = 0; for (short s : sound) peak = std::max(peak, abs(int(s)));
        if (peak < 250 || sound.size() < size_t(RATE)) return put(mine.get(), Silent);
        put(mine.get(), Matching);
        double gain = std::min(20.0, 26000.0 / peak); if (gain > 1) for (short& s : sound) s = short(s * gain); // help a quiet microphone
        std::vector<ai::Song> found;
        e = match(mine.get(), k, wav(sound), found);
        if (mine->stopped) return;
        if (!e.empty()) return put(mine.get(), Broken, e);
        if (found.empty()) return put(mine.get(), Nothing);
        { std::lock_guard<std::mutex> l(lock); if (current != mine) return; current.reset(); state = Now(); state.step = Found; }
        ai::show(found, true);
    }).detach();
}
void check(HWND notify) {
    window = notify; stop();
    auto mine = std::make_shared<net::Cancel>();
    { std::lock_guard<std::mutex> l(lock); current = mine; state = Now(); state.step = Checking; enough = false; }
    PostMessageW(window, WM_AI, 0, 0);
    std::thread([=] {
        std::vector<short> none; std::string e = record(mine.get(), none, false);
        if (!mine->stopped && !e.empty()) put(mine.get(), e == "none" ? NoMic : Blocked);
    }).detach();
}
void finish() { std::lock_guard<std::mutex> l(lock); enough = true; }
void stop() {
    std::shared_ptr<net::Cancel> old;
    { std::lock_guard<std::mutex> l(lock); old.swap(current); state = Now(); }
    if (old) old->stop();
}
Now now() { std::lock_guard<std::mutex> l(lock); return state; }
}
