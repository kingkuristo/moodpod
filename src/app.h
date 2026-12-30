// Shared pieces: settings, the taste list and the link to Ollama.
#pragma once
#include <windows.h>
#include <memory>
#include <string>
#include <vector>
#include "json.h"

#define APP_NAME L"MoodPod"
enum { WM_AI = WM_APP + 1, WM_TRAY, WM_SHOW_ISLAND, WM_PLAY_END, WM_PLAY_READY, WM_KEY_SAVED };

std::wstring wide(const std::string& s);
std::string narrow(const std::wstring& s);
std::wstring dataFile(const wchar_t* name); // in this app's own folder
std::string readFile(const std::wstring& path);
bool writeFile(const std::wstring& path, const std::string& data);

struct Look {
    std::string shape = "island", open = "hover", glass = "clear", tint = "dark", accent = "mint", size = "m";
    int opacity = 60; bool shots = true; // shots: frosted glass also appears in screenshots
};
struct Anchor { std::string h = "left", v = "top"; int x = 0, y = 0; bool known = false; };

struct Settings {
    Look look;
    Anchor anchor;
    bool pinned = true;
    std::string model = "llama3.2", unload = "1m"; // unload: how long the model stays in memory after a song
    std::string source = "ai";       // "ai" when it is ready, or always "quick"
    std::string mic;                 // the chosen microphone, or empty for the one Windows uses
    int volume = 40;                 // of previews, 0 to 100
    bool together = false;           // Ollama starts when a song needs it, and quits with MoodPod
    bool check = true, offer = true; // look songs up online; mention that AI can be set up
    bool load(); // false the very first time
    void save() const;
};
extern Settings settings;

struct Taste { // each list is kept short, oldest first
    std::vector<std::string> liked, disliked, recent;
    void load();
    void save() const;
};

namespace net { struct Cancel; }
namespace ai { struct Song { std::string title, artist, genre, reason; float score = 0; std::string id() const { return artist + " - " + title; } }; }
namespace music {
struct Found { bool known = false, real = false; std::string title, artist, genre, link, cover, preview; }; // known: the catalogue answered
Found look(const std::string& title, const std::string& artist, net::Cancel* cancel);
std::string cover(const std::string& url, net::Cancel* cancel); // the picture file, or empty
bool same(const ai::Song& a, const ai::Song& b);
}

namespace ai {
enum State { Idle, Busy, Done };
enum Fix { None, SetUp, StartOllama, Retry }; // what could make the next answer better
struct Now {
    State state = Idle; Song song; std::string mood, link, preview, notice; Fix fix = None;
    bool viaAi = false; int verdict = 0; // verdict: 1 liked, -1 disliked
    std::shared_ptr<std::string> cover;  // a picture file
    bool hummed = false, care = false;   // care: someone may be in danger, so there is no song
    std::vector<Song> others;            // other songs the hummed tune could be
};
struct Model { std::string name; double gb; };

void start(HWND notify);
void ask(const std::string& mood, bool waitForOllama = false);
void show(const std::vector<Song>& songs, bool hummed); // the first, with its cover; the rest as alternatives
void cancel();
Now now();
void clear();                     // back to the start
std::vector<Song> loved();        // newest first
void unlove(const std::string& id);
void judge(int verdict);          // asking for the same verdict again takes it back
void forgetTaste();
std::vector<Model> models();      // as last seen
void refresh();                   // look again for Ollama and its models
bool lookNow();                   // the same, but waits for the answer; true when Ollama is running
int running();                    // 1 yes, 0 no, -1 not known yet
bool ready();                     // Ollama is running and has the chosen model
bool sameModel(const std::string& a, const std::string& b);
std::wstring server();
bool wakeOllama();                // starts it without a window; false when it is not installed
void quitOllama();                // unless another app is using it
std::wstring ollamaApp();         // where it is installed, or empty
}

namespace picks { ai::Song pick(const std::string& mood, const Taste& taste); }

namespace setup { // installs Ollama and a model that suits this PC
enum Step { Offer, Fetching, Installing, Starting, Learning, Finished, Broken };
struct Now { Step step = Offer; double done = 0, total = 0; std::string error; };
struct Plan { std::string model; double gb; bool install; }; // gb: size of the model
Plan plan();
void start(HWND notify);
void cancel();
Now now();
inline bool working(const Now& n) { return n.step >= Fetching && n.step <= Learning; }
}

namespace hum { // finds a song from a hummed tune
enum Step { Rest, Checking, Listening, Matching, Found, Silent, Nothing, NoMic, Blocked, Broken };
struct Now { static const int BARS = 40; Step step = Rest; float level[BARS] = {}, part = 0; bool heard = false; std::string error; }; // heard: sound has come from the microphone
struct Key { std::string host, id, secret; };
#ifdef MOODPOD_HUM
bool ready();                     // is there a key?
bool validHost(const std::string& h);
bool save(const Key& k);          // an empty key forgets it
void start(HWND notify);
void check(HWND notify);          // only shows how loud the microphone is; nothing is kept or sent
std::vector<std::string> mics();  // as last seen
void useMic(const std::string& name);
std::string micName();            // the one that is used
void finish();                    // stop listening and search
void stop();
Now now();
static const bool on = true;
#else // left out of this build, so nothing in the app can use the microphone
static const bool on = false;
inline bool ready() { return false; }
inline bool save(const Key&) { return false; }
inline void start(HWND) {}
inline void check(HWND) {}
inline std::vector<std::string> mics() { return {}; }
inline void useMic(const std::string&) {}
inline std::string micName() { return ""; }
inline void finish() {}
inline void stop() {}
inline Now now() { return Now(); }
#endif
}

namespace play { bool start(HWND notify, const std::string& url); bool ready(WPARAM w); void setVolume(); void tidy(); enum { TIDY = 77 }; void stop(); bool playing(); }

#ifdef MOODPOD_HUM
void openKeys(HWND owner);
bool keysMessage(MSG& m);         // keyboard handling for that window
bool keysOpen();
#else
inline void openKeys(HWND) {}
inline bool keysMessage(MSG&) { return false; }
inline bool keysOpen() { return false; }
#endif
