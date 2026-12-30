// Quick picks: well-known songs sorted by mood, so MoodPod works with nothing else installed.
#include "app.h"
#include <algorithm>
#include <cstring>
#include <random>

namespace picks {
struct Song { const char *artist, *title; };
struct Mood { const char *name, *reason; std::vector<const char*> words; std::vector<Song> songs; }; // a word also matches longer forms of it, unless it ends in a dot
static const std::vector<Mood>& moods() {
    static const std::vector<Mood> all = {
        { "Chill", "Easygoing, for when there's nowhere to be.", { "chill", "lo-fi", "lofi", "relax", "easy", "mellow", "vibe", "laid back", "santai", "rileks", "lepak" },
          { { "Tame Impala", "The Less I Know the Better" }, { "Mac DeMarco", "Chamber of Reflection" }, { "Men I Trust", "Show Me How" }, { "Petit Biscuit", "Sunset Lover" }, { "Tycho", "Awake" }, { "Nujabes", "Feather" }, { "Frank Ocean", "Pink + White" }, { "Khruangbin", "White Gloves" }, { "Bonobo", "Kerala" }, { "Still Woozy", "Goodie Bag" }, { "Rex Orange County", "Sunflower" }, { "Crumb", "Locket" } } },
        { "Hype", "Big energy to get you moving.", { "hype", "energ", "party", "gym", "workout", "run.", "running", "pump", "danc", "move", "excit", "motivat", "semangat", "bersenam", "menari" },
          { { "Daft Punk", "One More Time" }, { "Survivor", "Eye of the Tiger" }, { "The Weeknd", "Blinding Lights" }, { "Kanye West", "Stronger" }, { "Eminem", "Lose Yourself" }, { "Queen", "Don't Stop Me Now" }, { "Dua Lipa", "Physical" }, { "Avicii", "Levels" }, { "Macklemore & Ryan Lewis", "Can't Hold Us" }, { "Mark Ronson", "Uptown Funk" }, { "Justice", "D.A.N.C.E." }, { "Fatboy Slim", "The Rockafeller Skank" } } },
        { "Down", "Something gentle that keeps you company.", { "sad", "down", "cry", "lonel", "alone", "heartbr", "broke", "miss", "hurt", "blue", "depress", "upset", "gloom", "funeral", "grie", "sedih", "rindu", "sunyi", "kecewa", "patah hati" },
          { { "Radiohead", "No Surprises" }, { "Adele", "Someone Like You" }, { "Coldplay", "The Scientist" }, { "Coldplay", "Fix You" }, { "Bon Iver", "Holocene" }, { "The Beatles", "Let It Be" }, { "R.E.M.", "Everybody Hurts" }, { "Lewis Capaldi", "Someone You Loved" }, { "Keane", "Somewhere Only We Know" }, { "Fleetwood Mac", "Landslide" }, { "Bill Withers", "Lean on Me" }, { "Simon & Garfunkel", "Bridge Over Troubled Water" } } },
        { "Cozy", "Warm and close, good with a hot drink.", { "cozy", "cosy", "rain", "home", "warm", "coffee", "tea.", "blanket", "autumn", "winter", "hujan", "rumah", "kopi", "selesa" },
          { { "Norah Jones", "Don't Know Why" }, { "Carpenters", "Rainy Days and Mondays" }, { "Ella Fitzgerald & Louis Armstrong", "Dream a Little Dream of Me" }, { "Jack Johnson", "Banana Pancakes" }, { "Iron & Wine", "Naked as We Came" }, { "Fleet Foxes", "White Winter Hymnal" }, { "Nick Drake", "Pink Moon" }, { "Corinne Bailey Rae", "Put Your Records On" }, { "Laufey", "From the Start" }, { "Feist", "Mushaboom" }, { "Van Morrison", "Into the Mystic" } } },
        { "Happy", "Bright and hard not to sing along to.", { "happy", "happi", "good mood", "great.", "joy", "cheer", "sunny", "sunshine", "smil", "fun.", "celebrat", "gembira", "seronok", "ceria" },
          { { "Pharrell Williams", "Happy" }, { "Katrina and the Waves", "Walking on Sunshine" }, { "Earth, Wind & Fire", "September" }, { "ABBA", "Dancing Queen" }, { "The Beatles", "Here Comes the Sun" }, { "Bill Withers", "Lovely Day" }, { "Lizzo", "Good as Hell" }, { "Vampire Weekend", "A-Punk" }, { "Stevie Wonder", "Signed, Sealed, Delivered (I'm Yours)" }, { "OutKast", "Hey Ya!" }, { "Electric Light Orchestra", "Mr. Blue Sky" }, { "Carly Rae Jepsen", "Run Away with Me" } } },
        { "Romantic", "Made for someone on your mind.", { "love", "romant", "crush", "date.", "kiss", "wedding", "valentine", "cinta", "sayang", "jatuh hati" },
          { { "Etta James", "At Last" }, { "Al Green", "Let's Stay Together" }, { "Ed Sheeran", "Perfect" }, { "Elvis Presley", "Can't Help Falling in Love" }, { "Daniel Caesar", "Best Part" }, { "John Legend", "All of Me" }, { "Beyonc\xC3\xA9", "Halo" }, { "The Temptations", "My Girl" }, { "Cigarettes After Sex", "Apocalypse" }, { "Sade", "By Your Side" }, { "Frankie Valli", "Can't Take My Eyes Off You" } } },
        { "Focus", "Few or no words, so your mind stays on the work.", { "focus", "study", "work.", "working", "code.", "coding", "concentrat", "reading", "writing", "deadline", "assignment", "exam", "fokus", "belajar", "kerja", "ulangkaji" },
          { { "Ludovico Einaudi", "Nuvole Bianche" }, { "Tycho", "A Walk" }, { "Hans Zimmer", "Time" }, { "Max Richter", "On the Nature of Daylight" }, { "Jon Hopkins", "Open Eye Signal" }, { "Aphex Twin", "Avril 14th" }, { "Nils Frahm", "Says" }, { "Explosions in the Sky", "Your Hand in Mine" }, { "Boards of Canada", "Roygbiv" }, { "ODESZA", "A Moment Apart" }, { "C418", "Sweden" } } },
        { "Fired up", "Loud, to let some of it out.", { "angry", "anger", "mad.", "rage", "furious", "annoy", "frustrat", "hate", "marah", "geram", "bengang" },
          { { "Rage Against the Machine", "Killing in the Name" }, { "Linkin Park", "One Step Closer" }, { "Paramore", "Misery Business" }, { "Alanis Morissette", "You Oughta Know" }, { "Nirvana", "Smells Like Teen Spirit" }, { "Foo Fighters", "The Pretender" }, { "Olivia Rodrigo", "good 4 u" }, { "System of a Down", "Toxicity" }, { "Muse", "Hysteria" }, { "Kelly Clarkson", "Since U Been Gone" }, { "Metallica", "Enter Sandman" } } },
        { "Calm", "Slow and soft, for winding down.", { "sleep", "night", "after work", "long day", "calm", "dream", "bed.", "peace", "quiet", "anxi", "nervous", "stress", "tired", "exhaust", "tidur", "malam", "tenang", "mengantuk", "penat", "letih" },
          { { "Marconi Union", "Weightless" }, { "Beach House", "Space Song" }, { "Sigur R\xC3\xB3s", "Hopp\xC3\xADpolla" }, { "Moby", "Porcelain" }, { "Mazzy Star", "Fade Into You" }, { "Cocteau Twins", "Cherry-Coloured Funk" }, { "Enya", "Only Time" }, { "Zero 7", "In the Waiting Line" }, { "The xx", "Intro" }, { "Air", "La femme d'argent" } } },
    };
    return all;
}
static int random(int n) { static std::mt19937 r(std::random_device{}()); return int(r() % unsigned(n)); }
static std::string idOf(const Song& s) { return std::string(s.artist) + " - " + s.title; }
static int place(const std::vector<std::string>& v, const std::string& id) { for (size_t i = v.size(); i > 0; i--) if (!_stricmp(v[i - 1].c_str(), id.c_str())) return int(i); return 0; }

ai::Song pick(const std::string& mood, const Taste& t) {
    std::string s = " ";
    for (unsigned char c : mood) s += c > 127 || isalnum(c) || c == '-' ? char(tolower(c)) : ' ';
    s += ' ';
    const Mood* best = nullptr; int most = 0; bool gloomy = false;
    for (auto& m : moods()) {
        int n = 0;
        for (std::string w : m.words) {
            if (w.back() == '.') w.back() = ' ';
            size_t at = s.find(" " + w);
            if (at == std::string::npos) continue;
            auto before = [&](const std::string& no) { return at >= no.size() && !s.compare(at - no.size(), no.size(), no); };
            if (before(" not") || before(" no") || before(" tak") || before(" tidak") || before("n t")) { gloomy = gloomy || !strcmp(m.name, "Happy"); continue; } // "not happy"
            n++;
        }
        if (n > most) { most = n; best = &m; }
    }
    bool understood = best || gloomy;
    if (!best) best = &moods()[gloomy ? 2 : random(2) * 4]; // something chill or happy suits most moods
    std::vector<const Song*> open;
    for (auto& i : best->songs) if (!place(t.disliked, idOf(i))) open.push_back(&i);
    if (open.empty()) for (auto& i : best->songs) open.push_back(&i);
    // Songs not given lately come first; when all of them were, the oldest come round again
    std::stable_sort(open.begin(), open.end(), [&](const Song* a, const Song* b) { return place(t.recent, idOf(*a)) < place(t.recent, idOf(*b)); });
    size_t fresh = 0; while (fresh < open.size() && !place(t.recent, idOf(*open[fresh]))) fresh++;
    const Song* c = open[random(int(fresh ? fresh : std::min<size_t>(3, open.size())))];
    ai::Song r; r.title = c->title; r.artist = c->artist; r.genre = best->name;
    r.reason = understood ? best->reason : "A safe pick, since quick picks don't know that mood yet.";
    return r;
}
}
