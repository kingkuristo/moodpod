// Looks a song up in Apple's music catalogue: is it real, and what does its cover look like?
// It is a free service that needs no account. Only the title and artist are sent.
#include "app.h"
#include "net.h"
#include <algorithm>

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
static std::wstring base() {
#ifdef MOODPOD_TEST
    if (const char* p = getenv("MP_WEB")) return L"http://127.0.0.1:" + wide(p);
#endif
    return L"https://itunes.apple.com";
}
Found look(const std::string& title, const std::string& artist, net::Cancel* cancel) {
    Found out;
    std::string t = plain(title, true), a = plain(artist, false), body;
    std::vector<std::wstring> stores = { L"US" };
    wchar_t here[8] = L""; GetGeoInfoW(GetUserGeoID(GEOCLASS_NATION), GEO_ISO2, here, 8, 0);
    if (wcslen(here) == 2 && stores[0] != here) stores.push_back(here); // then this PC's own country, for local artists
    for (auto& country : stores) {
        net::Ask q; q.cancel = cancel;
        q.url = base() + L"/search?media=music&entity=song&limit=15&country=" + country + L"&term=" + wide(net::encoded(artist + " " + title));
        Json j;
        if (net::get(q, body) != 200 || !Json::parse(body, j)) return Found(); // offline or busy: nothing is known
        out.known = true;
        int best = 0;
        for (auto& i : j["results"].a) {
            std::string who = plain(i["artistName"].str(), false);
            int like = likeness(plain(i["trackName"].str(), true), t);
            if (like <= best || who.empty() || a.empty() || (who.find(a) == std::string::npos && a.find(who) == std::string::npos)) continue;
            best = like;
            out.real = true; out.title = tidy(i["trackName"].str()); out.artist = i["artistName"].str(); out.genre = i["primaryGenreName"].str();
            out.link = i["trackViewUrl"].str(); out.cover = i["artworkUrl100"].str(); out.preview = i["previewUrl"].str();
        }
        if (out.real) break;
    }
    return out;
}
std::string cover(const std::string& url, net::Cancel* cancel) {
    std::string u = url, body; size_t at = u.rfind("100x100");
    if (at != std::string::npos) u.replace(at, 7, "200x200");
    net::Ask q; q.url = wide(u); q.cancel = cancel; q.most = 1000000;
    return net::get(q, body) == 200 ? body : "";
}
}
