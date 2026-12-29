#pragma once
// The player's own replay reviews: mistakes written down against the moment they happened, and what they add up to.
// No game or window code. One text file holds everything, and both the menu and the Ascend app write it.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace ascend::review {

struct Tag {
    std::string name;
    std::string fix; // What to do about it, in a few words. Empty for the player's own tags.
};

// From the player's own review log of May to November 2026: the mistakes that came up again and again, with the fixes
// written beside them.
inline const std::array<Tag, 20>& tags()
{
    static const std::array<Tag, 20> all{{
        {"Lazy challenge", "Challenge with intent, or fake it. Save your flip for the 50."},
        {"Overcommitted", "Check your boost and where your teammate is first. If they aren't back, fake it or shadow."},
        {"Challenged in corner", "Fake the challenge, then rotate behind your teammate."},
        {"Didn't challenge", "If your teammate is behind you, go early and fast."},
        {"Gave the ball away", "Look at where they are first. If nobody can reach you, keep it."},
        {"Bad first touch", "Know where the touch is going before you hit it."},
        {"Bad clear", "Clear to a corner or control it to a 50. Never the middle."},
        {"Bad shot", "Turn for the angle before you jump, and hit it with power."},
        {"Missed the ball", "Watch the ball, not the opponents. Don't rush the aerial."},
        {"Wasted flip", "Keep your flip until you need it, on defense most of all."},
        {"Boost over the play", "Take small pads and stay in the play."},
        {"Ran out of boost", "Take pads on the way back, and save some once a play is over."},
        {"Too far from teammate", "Grab pads and stay near the play, close enough for the next ball."},
        {"Too close to teammate", "Leave room for the 50 to go either way."},
        {"Rotated ball side", "Rotate behind your teammate, away from the ball."},
        {"Not back post", "Rotate to the back post and face the play."},
        {"Bad save", "Get momentum first, use one jump and keep the flip."},
        {"Hesitated", "Spot the easy ones and go straight away."},
        {"Tunnel vision", "Look around for bumps, demos and open teammates."},
        {"Kickoff", "Turn ball cam off early, and go only when the ball is free."},
    }};
    return all;
}
inline constexpr std::string_view goodTag = "Good play"; // Kept in the list, left out of the mistakes.
inline constexpr std::string_view untagged = "Other";

struct Note {
    std::string id;
    std::string replay;  // The replay's own id.
    std::string player;  // Whose play it is.
    std::string tag;     // Empty when only words were given.
    std::string text;
    std::string author;  // Empty for the player themselves.
    std::string match;   // What the replay was called, if it had a name.
    std::string map;
    std::string file;    // Where it was, for one that isn't among the player's own.
    int frame = 0;
    int clock = -1;      // Seconds on the match clock, or -1.
    bool overtime = false;
    int blue = 0, orange = 0; // The score then.
    int date = 0;        // The match's day, yyyymmdd.
    long long written = 0;

    bool good() const { return tag == goodTag; }
    std::string kind() const { return tag.empty() ? std::string{untagged} : tag; }
};

inline std::string trimmed(std::string_view text)
{
    const auto space = [](char c) { return static_cast<unsigned char>(c) <= ' '; };
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    return std::string{text};
}
inline std::string lowered(std::string_view text)
{
    std::string out{text};
    for (auto& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return out;
}

inline std::string escaped(std::string_view text)
{
    std::string out;
    for (const char c : text) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else if (c == '\n') out += "\\n";
        else if (c != '\r') out += c;
    }
    return out;
}
inline std::string unescaped(std::string_view text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 == text.size()) { out += text[i]; continue; }
        const char next = text[++i];
        out += next == 't' ? '\t' : next == 'n' ? '\n' : next;
    }
    return out;
}

inline std::string formatNote(const Note& note)
{
    std::string out = "note";
    const auto put = [&out](std::string_view value) { out += '\t'; out += escaped(value); };
    for (const auto* text : {&note.id, &note.replay, &note.player, &note.tag, &note.text, &note.author, &note.match, &note.map, &note.file}) put(*text);
    for (const long long value : {static_cast<long long>(note.frame), static_cast<long long>(note.clock), static_cast<long long>(note.overtime),
             static_cast<long long>(note.blue), static_cast<long long>(note.orange), static_cast<long long>(note.date), note.written}) put(std::to_string(value));
    return out;
}
inline bool parseNote(std::string_view line, Note& note)
{
    std::vector<std::string> fields;
    for (std::size_t at = 0;;) {
        const auto tab = line.find('\t', at);
        fields.push_back(unescaped(line.substr(at, tab == std::string_view::npos ? tab : tab - at)));
        if (tab == std::string_view::npos) break;
        at = tab + 1;
    }
    if (fields.size() < 17 || fields[0] != "note" || fields[1].empty() || fields[2].empty()) return false;
    std::size_t next = 1;
    for (auto* text : {&note.id, &note.replay, &note.player, &note.tag, &note.text, &note.author, &note.match, &note.map, &note.file}) *text = fields[next++];
    const auto number = [&] { return std::strtoll(fields[next++].c_str(), nullptr, 10); };
    note.frame = static_cast<int>(std::max(0ll, number()));
    note.clock = static_cast<int>(number());
    note.overtime = number() != 0;
    note.blue = static_cast<int>(number());
    note.orange = static_cast<int>(number());
    note.date = static_cast<int>(number());
    note.written = number();
    return true;
}

inline std::string newId()
{
    static int number = 0;
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()) + "-" + std::to_string(++number);
}

// "2:41", or "+0:12" in overtime.
inline std::string clockText(const Note& note)
{
    if (note.clock < 0) return {};
    char out[16];
    std::snprintf(out, sizeof(out), "%s%d:%02d", note.overtime ? "+" : "", note.clock / 60, note.clock % 60);
    return out;
}

// ---- What they add up to ------------------------------------------------------------------

struct Count {
    std::string tag;
    int times = 0, replays = 0;
    std::string fix;
};
inline constexpr std::size_t recentReplays = 10;

// The mistakes in the last few replays reviewed, most common first. Ties go to the one seen in more replays, then the
// newer one. Notes with only words are counted apart, never as a mistake to work on.
inline std::vector<Count> summary(const std::vector<Note>& notes, std::size_t most = recentReplays)
{
    std::map<std::string, std::pair<int, long long>> played; // By replay: its day, and when it was last written about.
    for (const auto& note : notes) {
        auto& at = played[note.replay];
        at = {std::max(at.first, note.date), std::max(at.second, note.written)};
    }
    std::vector<std::pair<std::pair<int, long long>, std::string>> order;
    for (const auto& [replay, at] : played) order.push_back({at, replay});
    std::ranges::sort(order, std::greater{});
    if (most && order.size() > most) order.resize(most);
    std::set<std::string> kept;
    for (const auto& [at, replay] : order) kept.insert(replay);

    struct Sum { int times = 0; std::set<std::string> replays; long long newest = 0; };
    std::map<std::string, Sum> sums;
    for (const auto& note : notes) {
        if (note.good() || note.tag.empty() || !kept.contains(note.replay)) continue;
        auto& sum = sums[note.tag];
        ++sum.times;
        sum.replays.insert(note.replay);
        sum.newest = std::max(sum.newest, note.written);
    }
    std::vector<std::pair<Count, long long>> out;
    for (const auto& [tag, sum] : sums) {
        const auto known = std::ranges::find(tags(), tag, &Tag::name);
        out.push_back({{tag, sum.times, static_cast<int>(sum.replays.size()), known == tags().end() ? std::string{} : known->fix}, sum.newest});
    }
    std::ranges::stable_sort(out, [](const auto& a, const auto& b) {
        return std::tuple{a.first.times, a.first.replays, a.second} > std::tuple{b.first.times, b.first.replays, b.second};
    });
    std::vector<Count> counts;
    for (auto& [count, newest] : out) counts.push_back(std::move(count));
    return counts;
}
inline int reviewed(const std::vector<Note>& notes)
{
    std::set<std::string> replays;
    for (const auto& note : notes) replays.insert(note.replay);
    return static_cast<int>(replays.size());
}

// ---- The file -----------------------------------------------------------------------------

class Book {
public:
    explicit Book(std::filesystem::path file) : file_(std::move(file)) { refresh(); }

    const std::vector<Note>& notes() const { return notes_; }
    // The player's own tags, oldest first. One lasts as long as a note has it, so a misspelled one goes with its note.
    std::vector<std::string> custom() const
    {
        std::vector<std::string> out;
        for (const auto& note : notes_)
            if (!note.tag.empty() && !note.good() && std::ranges::find(tags(), note.tag, &Tag::name) == tags().end()
                && std::ranges::find(out, note.tag) == out.end()) out.push_back(note.tag);
        return out;
    }
    unsigned revision() const { return revision_; }

    // Takes in what the other program wrote. Cheap enough for every second or so.
    void refresh(bool surely = false)
    {
        std::error_code error;
        const auto time = std::filesystem::last_write_time(file_, error);
        if (error || (time == time_ && !surely)) return;
        std::ifstream in(file_, std::ios::binary);
        if (!in) return;
        std::vector<Note> notes;
        std::vector<std::string> other;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            Note note;
            if (parseNote(line, note)) notes.push_back(std::move(note));
            else if (!line.empty() && line != heading) other.push_back(line); // From a newer version: kept as it is.
        }
        if (in.bad()) return;
        notes_ = std::move(notes), other_ = std::move(other);
        time_ = time;
        ++revision_;
    }

    // Each change is made on top of what is on disk now, and undone if the disk refuses it. Two writes can carry the same
    // time, so these always read it.
    bool add(Note note)
    {
        refresh(true);
        const auto before = notes_;
        if (note.written == 0) note.written = static_cast<long long>(std::time(nullptr));
        if (note.id.empty()) note.id = newId();
        notes_.push_back(std::move(note));
        return save(before);
    }
    bool change(const std::string& id, const std::string& tag, const std::string& text)
    {
        refresh(true);
        const auto before = notes_;
        const auto at = std::ranges::find(notes_, id, &Note::id);
        if (at == notes_.end()) return false;
        at->tag = tag, at->text = text;
        return save(before);
    }
    bool remove(const std::string& id)
    {
        refresh(true);
        const auto before = notes_;
        if (!std::erase_if(notes_, [&](const Note& note) { return note.id == id; })) return true;
        return save(before);
    }
    // Typed words as a tag. One that already exists, in any letters, is used as it is.
    std::string tagFor(std::string_view words) const
    {
        auto name = trimmed(words);
        std::ranges::replace(name, '\n', ' ');
        for (const auto& tag : tags()) if (lowered(tag.name) == lowered(name)) return tag.name;
        if (lowered(name) == lowered(goodTag)) return std::string{goodTag};
        for (const auto& tag : custom()) if (lowered(tag) == lowered(name)) return tag;
        return name;
    }

private:
    static constexpr std::string_view heading = "Ascend replay reviews 1";
    bool save(const std::vector<Note>& before)
    {
        ++revision_;
        auto next = file_;
        next += ".new";
        std::error_code error;
        {
            std::ofstream out(next, std::ios::binary | std::ios::trunc);
            out << heading << '\n';
            for (const auto& note : notes_) out << formatNote(note) << '\n';
            for (const auto& line : other_) out << line << '\n';
            out.flush();
            if (!out) { notes_ = before; return false; }
        }
        if (std::filesystem::exists(file_, error)) {
            auto backup = file_;
            backup += ".bak";
            std::filesystem::copy_file(file_, backup, std::filesystem::copy_options::overwrite_existing, error);
        }
        error.clear();
        std::filesystem::rename(next, file_, error);
        // A virus scanner or the other program can have it open for a moment.
        for (int again = 0; error && again < 10; ++again) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            error.clear();
            std::filesystem::rename(next, file_, error);
        }
        if (error) { notes_ = before; return false; }
        time_ = std::filesystem::last_write_time(file_, error);
        return true;
    }

    std::filesystem::path file_;
    std::filesystem::file_time_type time_{};
    std::vector<Note> notes_;
    std::vector<std::string> other_;
    unsigned revision_ = 0;
};

} // namespace ascend::review
