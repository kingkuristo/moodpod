// One small web request at a time, on this PC or over HTTPS.
#pragma once
#include <windows.h>
#include <functional>
#include <mutex>
#include <string>

namespace net {
struct Cancel { // lets another thread stop a request that is under way
    std::mutex lock; void* request = nullptr; bool stopped = false;
    void stop();
};
struct Ask {
    std::wstring url;
    const std::string* post = nullptr;
    std::wstring type = L"application/json"; // of what is posted
    int wait = 8000;              // milliseconds without an answer before giving up
    size_t most = 4000000;        // larger answers are refused; not used with `each`
    Cancel* cancel = nullptr;
    std::function<bool(const char*, DWORD, double, double)> each; // takes the answer in pieces: data, size, received, total
};
int get(const Ask& a, std::string& body); // the HTTP status, or 0 when there was no complete answer
std::string encoded(const std::string& s);
}
