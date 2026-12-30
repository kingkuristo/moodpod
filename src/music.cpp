// Looks a song up in MusicBrainz, a free and open music encyclopedia: is it real, and which
// album is it on? The cover comes from the Cover Art Archive. Only the title and artist are sent.
#include "app.h"
#include "net.h"
#include <algorithm>
#include <mutex>

namespace music {
// "Señorita (feat. X) - Remastered" and "senorita" should count as the same title
static std::string plain(const std::string& s, bool title) {
    std::wstring w = wide(s), f(w.size() * 4 + 4, 0);
    int n = w.empty() ? 0 : FoldStringW(MAP_COMPOSITE, w.c_str(), int(w.size()), &f[0], int(f.size())); // splits letters from their accents
    f.resize(n > 0 ? n : 0);
    if (title) for (auto cut : { L"(", L"[", L" - ", L" feat", L" ft." }) { size_t at = f.find(cut); if (at != std::wstring::npos && at > 0) f.resize(at); }
    std::wstring r;
    for (wchar_t c : f) {
        if (c >= 0x300 && c < 0x370) continue;
        if (c == L'&') r += L"and";
        else if (IsCharAlphaNumericW(c)) r += wchar_t(towlower(c));
    }
    if (r.compare(0, 3, L"the") == 0 && r.size() > 6) r.erase(0, 3);
    return r.empty() ? s : narrow(r);
}
static std::string tidy(const std::string& s) { // "Song (2011 Remaster)" is just "Song"; "(I'm Yours)" stays
    std::string low; for (unsigned char c : s) low += char(c < 128 ? tolower(c) : c);
    for (auto open : { " (", " [", " - " }) {
        size_t at = low.find(open);
        if (at == std::string::npos || !at) continue;
        for (auto w : { "remaster", "version", "feat.", "with ", "edit", "mix", "mono", "stereo", "live", "deluxe", "bonus" }) if (low.find(w, at) != std::string::npos) return s.substr(0, at);
    }
    return s;
}
static int likeness(const std::string& a, const std::string& b) { // 2 the same, 1 one begins with the other, 0 different
    if (a == b) return 2;
    size_t n = std::min(a.size(), b.size());
    return n >= 5 && !a.compare(0, n, b, 0, n) ? 1 : 0;
}
bool same(const ai::Song& a, const ai::Song& b) { return likeness(plain(a.title, true), plain(b.title, true)) == 2 && plain(a.artist, false) == plain(b.artist, false); }
static std::wstring at(const wchar_t* site) {
#ifdef MOODPOD_TEST
    if (const char* p = getenv("MP_WEB")) return L"http://127.0.0.1:" + wide(p);
#endif
    return site;
}
static std::wstring pictures() {
#ifdef MOODPOD_TEST
    if (const char* p = getenv("MP_ART")) return wide(p); // an HTTPS server, to test redirects
#endif
    return at(L"https://coverartarchive.org");
}
static std::string words(const std::string& s) { // for the search: every word must appear, in any order
    std::string r, w;
    for (unsigned char c : s + " ") {
        if (c > 127 || isalnum(c) || (c == '.' && !w.empty()) || (c == '\'' && !w.empty())) { w += char(c); continue; }
        std::string low; for (unsigned char k : w) low += char(tolower(k));
        if (!w.empty() && low != "and" && low != "the" && low != "or" && low != "not") r += (r.empty() ? "" : " AND ") + w; // some of these also have a meaning to the search
        w.clear();
    }
    return r;
}
static std::string genreOf(const Json& tags) { // people tag songs with all kinds of things, so only known genres count
    static const char* const known[] = { "rock", "pop", "indie rock", "indie pop", "alternative rock", "hip hop", "r&b", "soul", "funk", "disco", "jazz", "blues", "folk", "indie folk", "country", "electronic", "ambient", "house", "techno", "trance", "dance", "synth-pop", "synthpop", "electropop", "dream pop", "shoegaze", "downtempo", "trip hop", "lo-fi", "chillwave", "neo-soul", "classical", "modern classical", "post-rock", "metal", "heavy metal", "hard rock", "punk", "pop punk", "pop rock", "soft rock", "singer-songwriter", "reggae", "latin", "psychedelic rock", "psychedelic pop", "nu metal", "grunge", "gospel", "swing", "new wave", "piano", "soundtrack", "k-pop", "j-pop", "drum and bass", "big beat" };
    std::string best; int most = 0;
    for (auto& i : tags.a) for (auto k : known) if (i["name"].str() == k && i["count"].num() > most) { most = i["count"].num(); best = k; }
    if (best == "r&b" || best == "k-pop" || best == "j-pop") { best[0] = char(toupper(best[0])); best[2] = char(toupper(best[2])); } else if (!best.empty()) best[0] = char(toupper(best[0]));
    return best;
}
static bool search(const std::string& query, net::Cancel* cancel, Json& out) {
    static std::mutex turn; static ULONGLONG last; // MusicBrainz asks for at most one search a second
    std::lock_guard<std::mutex> l(turn);
    ULONGLONG now = GetTickCount64(); if (last && now - last < 1100) Sleep(DWORD(1100 - (now - last)));
    last = GetTickCount64();
    std::string body; net::Ask q; q.cancel = cancel;
    q.url = at(L"https://musicbrainz.org") + L"/ws/2/recording?fmt=json&limit=40&query=" + wide(net::encoded(query));
    return net::get(q, body) == 200 && Json::parse(body, out);
}
Found look(const std::string& title, const std::string& artist, net::Cancel* cancel) {
    Found out;
    std::string t = plain(title, true), a = plain(artist, false), who = words(artist), name;
    { size_t cut = title.find(" ("); for (char c : cut == std::string::npos ? title : title.substr(0, cut)) name += c == '"' || c == '\\' ? ' ' : c; }
    if (a.empty() || who.empty()) return out;
    struct Album { std::string id, date; int rank; };
    std::vector<Album> albums; int best = 0;
    for (auto& query : { "recording:\"" + name + "\" AND artist:(" + who + ")", "recording:(" + words(name) + ") AND artist:(" + who + ")" }) {
        Json j;
        if (cancel && cancel->stopped) return Found();
        if (words(name).empty() && best == 0 && out.known) break;
        if (!search(query, cancel, j)) return Found(); // offline or busy: nothing is known
        out.known = true;
        for (auto& i : j["recordings"].a) {
            std::string by; for (auto& c : i["artist-credit"].a) by += c["name"].str() + c["joinphrase"].str();
            std::string b = plain(by, false); int like = likeness(plain(i["title"].str(), true), t);
            if (!like || b.empty() || (b.find(a) == std::string::npos && a.find(b) == std::string::npos)) continue;
            if (like > best) { best = like; albums.clear(); out.real = true; out.title = tidy(i["title"].str()); out.artist = by; out.genre.clear(); }
            if (like < best) continue;
            if (out.genre.empty()) out.genre = genreOf(i["tags"]);
            for (auto& r : i["releases"].a) { // prefer the album it first came out on, then its single, then anything else
                const Json& g = r["release-group"]; Album x; x.id = g["id"].str(); x.date = r["date"].str("9999");
                if (x.id.size() != 36 || x.id.find_first_not_of("0123456789abcdef-") != std::string::npos) continue;
                std::string kind = g["primary-type"].str();
                x.rank = (r["status"].str("Official") == "Official" ? 0 : 20) + (g["secondary-types"].a.empty() ? 0 : 10) + (kind == "Album" ? 0 : kind == "EP" ? 1 : kind == "Single" ? 2 : 5);
                albums.push_back(x);
            }
        }
        if (out.real) break;
    }
    std::stable_sort(albums.begin(), albums.end(), [](const Album& p, const Album& q) { return p.rank != q.rank ? p.rank < q.rank : p.date < q.date; });
    for (auto& x : albums) if (out.albums.size() < 3 && std::find(out.albums.begin(), out.albums.end(), x.id) == out.albums.end()) out.albums.push_back(x.id);
    return out;
}
std::string cover(const std::vector<std::string>& albums, net::Cancel* cancel, std::string& page) {
    for (auto& id : albums) { // not every album has a picture
        std::string body; net::Ask q; q.cancel = cancel; q.most = 1500000; q.url = pictures() + L"/release-group/" + wide(id) + L"/front-250";
        if (cancel && cancel->stopped) break;
        if (net::get(q, body) == 200 && !body.empty()) { page = "https://musicbrainz.org/release-group/" + id; return body; }
    }
    return "";
}
}
