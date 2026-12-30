// Saved settings and the taste list, in %APPDATA%\\MoodPodIsland.
#include "app.h"
#include <shlobj.h>
#include <algorithm>

std::wstring wide(const std::string& s) {
    std::wstring r(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &r[0], int(r.size()));
    return r;
}
std::string narrow(const std::wstring& s) {
    std::string r(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), &r[0], int(r.size()), nullptr, nullptr);
    return r;
}

// ---------- files ----------
std::wstring dataFile(const wchar_t* name) {
    wchar_t dir[MAX_PATH] = L"";
    SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, dir);
    std::wstring d = std::wstring(dir) + L"\\MoodPodIsland";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\" + name;
}
std::string readFile(const std::wstring& path) {
    std::string r;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return r;
    char part[4096]; DWORD n;
    while (ReadFile(f, part, sizeof part, &n, nullptr) && n) r.append(part, n);
    CloseHandle(f);
    return r;
}
bool writeFile(const std::wstring& path, const std::string& data) { // never leaves a half-written file
    std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    bool ok = WriteFile(f, data.data(), DWORD(data.size()), &n, nullptr) && n == data.size();
    CloseHandle(f);
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

// ---------- settings ----------
Settings settings;

static void pick(std::string& to, const Json& v, std::initializer_list<const char*> allowed) {
    for (auto a : allowed) if (v.str() == a) to = a;
}
bool Settings::load() {
    Json j;
    if (!Json::parse(readFile(dataFile(L"settings.json")), j)) return false;
    const Json& l = j["look"];
    pick(look.shape, l["shape"], { "island", "panel" });
    pick(look.open, l["open"], { "hover", "click" });
    pick(look.glass, l["glass"], { "clear", "frosted" });
    pick(look.tint, l["tint"], { "dark", "light" });
    pick(look.accent, l["accent"], { "amber", "ice", "mint", "violet", "rose" });
    pick(look.size, l["size"], { "s", "m", "l" });
    look.shots = l["shots"].truth(look.shots);
    look.opacity = std::max(15, std::min(95, l["opacity"].num(look.opacity)));
    pinned = j["pinned"].truth(pinned);
    pick(unload, j["unload"], { "0", "1m", "5m" });
    pick(source, j["source"], { "ai", "quick" });
    together = j["together"].truth(together);
    check = j["check"].truth(check); offer = j["offer"].truth(offer);
    mic = j["mic"].str();
    volume = std::max(0, std::min(100, j["volume"].num(volume)));
    if (!j["model"].str().empty()) model = j["model"].str();
    const Json& a = j["anchor"];
    if (a.type == Json::Object) {
        pick(anchor.h, a["h"], { "left", "center", "right" });
        pick(anchor.v, a["v"], { "top", "bottom" });
        anchor.x = a["x"].num(); anchor.y = a["y"].num(); anchor.known = true;
    }
    return true;
}
void Settings::save() const {
    Json l = Json::object(), a = Json::object(), j = Json::object();
    l.set("shape", look.shape).set("open", look.open).set("glass", look.glass).set("tint", look.tint)
        .set("accent", look.accent).set("size", look.size).set("opacity", look.opacity).set("shots", look.shots);
    a.set("h", anchor.h).set("v", anchor.v).set("x", anchor.x).set("y", anchor.y);
    j.set("look", l).set("pinned", pinned).set("model", model).set("unload", unload).set("source", source).set("check", check).set("offer", offer).set("together", together).set("mic", mic).set("volume", volume);
    if (anchor.known) j.set("anchor", a);
    writeFile(dataFile(L"settings.json"), j.dump());
}

void Taste::load() {
    Json j;
    if (!Json::parse(readFile(dataFile(L"taste.json")), j)) return;
    auto get = [&](const char* k, std::vector<std::string>& to) { to.clear(); for (auto& s : j[k].a) if (!s.str().empty()) to.push_back(s.str()); };
    get("liked", liked); get("disliked", disliked); get("recent", recent);
}
void Taste::save() const {
    Json j = Json::object();
    auto put = [&](const char* k, const std::vector<std::string>& v) { Json a = Json::array(); for (auto& s : v) a.a.push_back(s); j.set(k, a); };
    put("liked", liked); put("disliked", disliked); put("recent", recent);
    writeFile(dataFile(L"taste.json"), j.dump());
}
