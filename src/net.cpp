#include "net.h"
#include <winhttp.h>

namespace net {
void Cancel::stop() {
    std::lock_guard<std::mutex> l(lock);
    stopped = true;
    if (request) { WinHttpCloseHandle(request); request = nullptr; }
}
static int once(const Ask& a, std::string& body, std::wstring& moved) {
    body.clear();
    wchar_t host[256] = L"", path[2048] = L"";
    URL_COMPONENTS u{}; u.dwStructSize = sizeof u; u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = path; u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(a.url.c_str(), 0, 0, &u)) return 0;
    bool local = !wcscmp(host, L"127.0.0.1"), tls = u.nScheme == INTERNET_SCHEME_HTTPS;
    if (!tls && !local) return 0; // nothing travels the internet in the open
    int status = 0;
    HINTERNET s = WinHttpOpen(L"MoodPod/1.0.1 ( https://github.com/kingkuristo/moodpod )", local ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0), c = nullptr, r = nullptr;
    if (s) { WinHttpSetTimeouts(s, 5000, 5000, 10000, a.wait); c = WinHttpConnect(s, host, u.nPort, 0); }
    if (c) r = WinHttpOpenRequest(c, a.post ? L"POST" : L"GET", path, nullptr, nullptr, nullptr, tls ? WINHTTP_FLAG_SECURE : 0);
    if (r) { DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER; WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never); } // get() follows them
    if (r && a.cancel) {
        std::lock_guard<std::mutex> l(a.cancel->lock);
        if (a.cancel->stopped) { WinHttpCloseHandle(r); r = nullptr; } else a.cancel->request = r;
    }
    std::wstring head = L"Content-Type: " + a.type;
    DWORD size = a.post ? DWORD(a.post->size()) : 0;
    if (r && WinHttpSendRequest(r, a.post ? head.c_str() : nullptr, DWORD(-1), a.post ? (void*)a.post->data() : nullptr, size, size, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD code = 0, n = sizeof code; wchar_t length[32] = L""; DWORD ln = sizeof length;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr);
        double total = WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH, nullptr, length, &ln, nullptr) ? wcstod(length, nullptr) : 0, got = 0;
        static const DWORD PART = 65536; std::string part(PART, 0);
        bool ok = false, wanted = true;
        while (wanted && (ok = WinHttpReadData(r, &part[0], PART, &n)) && n) {
            got += n;
            if (a.each && code == 200) wanted = a.each(part.data(), n, got, total);
            else { body.append(part, 0, n); wanted = body.size() < a.most; }
        }
        if (ok && wanted && (!total || got == total)) status = int(code);
        wchar_t to[2048] = L""; DWORD tn = sizeof to;
        if (code >= 301 && code <= 308 && WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, nullptr, to, &tn, nullptr)) moved = to;
    }
    if (r) {
        if (!a.cancel) WinHttpCloseHandle(r);
        else { std::lock_guard<std::mutex> l(a.cancel->lock); if (a.cancel->request) { WinHttpCloseHandle(r); a.cancel->request = nullptr; } } // otherwise stop() closed it
    }
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return status;
}
int get(const Ask& a, std::string& body) { // follows redirects itself: always over HTTPS, even when a site points to its plain address
    Ask q = a; int status = 0;
    for (int i = 0; i < 8; i++) {
        std::wstring moved; status = once(q, body, moved);
        if (moved.empty() || (q.cancel && q.cancel->stopped)) return status;
        size_t host = q.url.find(L"://");
        if (!moved.compare(0, 2, L"//")) moved = q.url.substr(0, host + 1) + moved;
        else if (moved[0] == L'/') moved = q.url.substr(0, q.url.find(L'/', host + 3)) + moved;
        if (!moved.compare(0, 7, L"http://") && moved.compare(7, 9, L"127.0.0.1")) moved.insert(4, L"s");
        q.url = moved; q.post = nullptr;
    }
    return 0;
}
std::string encoded(const std::string& s) {
    std::string r; char t[4];
    for (unsigned char c : s) if (c < 128 && (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')) r += char(c); else { snprintf(t, sizeof t, "%%%02X", c); r += t; }
    return r;
}
}
