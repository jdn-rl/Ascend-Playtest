#pragma once

// Sensei's lines as the player can rewrite them. Every place that shows or says a line asks the book for the
// player's version first, so a rewritten line never comes with its old words or its old recording.
//
// A line is named by its text in MechanicsLabText.h. The file also keeps a short id, so an edit survives a
// later rewrite of that default text.

#include "MechanicsLabTutor.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace ascend::lab {

// ---- Every line he says ---------------------------------------------------------------

struct LineInfo {
    std::string id;       // "step/12/turn": kept in the file beside the words.
    int group = 0;        // Into lineGroups().
    std::string about;    // Where the player hears it.
    std::string original; // May hold {control} words, and %d where a measured number goes.
    std::string spoken;   // What the recording says, when the subtitle carries a number.
};

inline const std::vector<std::string>& lineGroups()
{
    static const auto groups = [] {
        std::vector<std::string> names;
        for (const auto& mechanic : text::mechanics) names.emplace_back(mechanic.name);
        names.insert(names.end(), {"Rep Feedback", "Praise", "Lesson Talk", "H-O-R-S-E"});
        return names;
    }();
    return groups;
}

inline const std::vector<LineInfo>& lineCatalog()
{
    static const auto lines = [] {
        constexpr int feedback = mechanicCount, praise = mechanicCount + 1, talk = mechanicCount + 2, horse = mechanicCount + 3;
        std::vector<LineInfo> all;
        // A line used twice is listed once: one edit changes both.
        const auto add = [&](std::string id, int group, std::string about, std::string original, const char* spoken = nullptr) {
            if (original.empty() || std::ranges::any_of(all, [&](const LineInfo& line) { return line.original == original; })) return;
            all.push_back({std::move(id), group, std::move(about), std::move(original), spoken ? spoken : ""});
        };
        for (int m = 0; m < static_cast<int>(mechanicCount); ++m) {
            add("why/" + std::to_string(m), m, "When the mechanic's page opens", text::mechanics[static_cast<std::size_t>(m)].why);
            for (const auto drill : drillsFor(static_cast<Mechanic>(m))) {
                const auto i = static_cast<std::size_t>(drill);
                const auto& step = text::step(drill);
                const std::string id = "step/" + std::to_string(i) + "/", title = step.title;
                add(id + "0", m, title + ": explaining", step.intro[0]);
                add(id + "1", m, title + ": explaining, second line", step.intro[1]);
                add(id + "turn", m, title + ": your turn", step.yourTurn);
            }
        }
        for (int i = 1; i <= static_cast<int>(lastCheck); ++i) {
            const auto check = text::check(static_cast<Check>(i));
            add("check/" + std::to_string(i), feedback, std::string("After a rep: ") + check.chip, check.advice, check.spoken);
        }
        const auto list = [&](const char* id, int group, const char* about, const auto& words) {
            int n = 0;
            for (const char* line : words) add(id + std::to_string(n++), group, about, line);
        };
        list("praise/", praise, "After a clean rep", text::praise);
        list("praise/scenario/", praise, "After winning a situation", text::scenarioPraise);
        list("praise/versus/", praise, "After a goal on him", text::versusPraise);
        add("faster", praise, "Slow step, going up a speed", text::faster);
        add("fullSpeed", praise, "Slow step, reaching full speed", text::fullSpeed);
        add("tooFar", talk, "You drove away from the start", text::tooFar);
        add("welcome", talk, "The Lab's first page", text::welcome);
        add("allLearned", talk, "Everything learned", text::allLearned);
        add("bindLine", talk, "Air roll is not bound", text::bindLine);
        add("sideLine", talk, "Choosing an air roll side", text::sideLine);
        add("sideRollLine", talk, "Choosing a side for the air roll lesson", text::sideRollLine);
        add("offerStep", talk, "A step is finished", text::offerStep);
        add("offerFull", talk, "The mechanic is learned", text::offerFull);
        add("offerLast", talk, "The last step is finished", text::offerLast);
        add("offerScenario", talk, "A situation is won", text::offerScenario);
        add("horseRules", horse, "The H-O-R-S-E page opens", text::horseRules);
        for (std::size_t i = 0; i < horseShots.size(); ++i) add("horseCall/" + std::to_string(i), horse, "Calling a shot", Tutor::horseCall(horseShots[i]));
        add("horseTurn", horse, "Your turn", text::horseTurn);
        list("horseMatched/", horse, "You matched a shot", text::horseMatched);
        add("horseLost", horse, "You lose", text::horseLost);
        add("horseWon", horse, "You win", text::horseWon);
        add("horsePerfect", horse, "You win without a letter", text::horsePerfect);
        return all;
    }();
    return lines;
}

// Whether `words` is `original`, with %d standing for a measured number. `number` gets that number.
inline bool lineMatches(std::string_view original, std::string_view words, std::string* number = nullptr)
{
    const auto at = original.find("%d");
    if (at == std::string_view::npos) return original == words;
    const auto head = original.substr(0, at), tail = original.substr(at + 2);
    if (words.size() <= head.size() + tail.size() || !words.starts_with(head) || !words.ends_with(tail)) return false;
    const auto value = words.substr(head.size(), words.size() - head.size() - tail.size());
    if (value.find_first_not_of("-0123456789") != std::string_view::npos) return false;
    if (number) *number = value;
    return true;
}

inline std::string withNumber(std::string words, std::string_view number)
{
    for (auto at = words.find("%d"); !number.empty() && at != std::string::npos; at = words.find("%d")) words.replace(at, 2, number);
    return words;
}

// The catalog entry for a line as it is shown, numbers included. Empty for words he does not say.
inline const LineInfo* findLine(std::string_view words)
{
    for (const auto& line : lineCatalog())
        if (line.original == words || lineMatches(line.original, words)) return &line;
    return nullptr;
}

// A step of a lesson, as the tutorial editor and the saved file name it.
inline std::string stepKey(Drill drill) { return "step/" + std::to_string(static_cast<int>(drill)); }

// ---- The player's words ---------------------------------------------------------------

// Shared by the menu, the game thread and the HUD, so every call locks.
class LineBook {
public:
    static constexpr std::size_t longest = 220; // Two rows of subtitle.
    static constexpr std::size_t recentLines = 20;

    // Why these words can't replace `original`. Empty when they can.
    static std::string problem(std::string_view original, std::string_view words)
    {
        if (words.find_first_not_of(' ') == std::string_view::npos) return "Type something first, or restore the original.";
        if (words.size() > longest) return "Too long. Keep it under " + std::to_string(longest) + " characters.";
        for (std::size_t at = 0; (at = words.find_first_of("{}", at)) != std::string_view::npos;) {
            const auto end = words[at] == '{' ? words.find('}', at) : std::string_view::npos;
            const auto token = end == std::string_view::npos ? std::string_view{} : words.substr(at, end - at + 1);
            static constexpr std::string_view known[]{"{jump}", "{boost}", "{roll}", "{back}", "{forward}", "{against}", "{letgo}", "{confirm}", "{again}"};
            if (std::ranges::find(known, token) == std::end(known))
                return "Braces are for your controls: {jump} {boost} {roll} {back} {forward} {against} {letgo} {confirm} {again}.";
            at = end + 1;
        }
        if (words.find("%d") != std::string_view::npos && original.find("%d") == std::string_view::npos)
            return "%d only works in a line that measures something.";
        return {};
    }

    // Reads the saved edits. A missing file is no edits. False when part of it could not be read, and then the
    // old file is kept beside the new one before anything is written over it.
    bool load(std::filesystem::path file)
    {
        std::lock_guard lock(mutex_);
        file_ = std::move(file);
        edits_.clear();
        removals_.clear();
        added_.clear();
        clearPlan();
        dirty_ = damaged_ = false;
        ++version_;
        undo_.clear();
        redo_.clear();
        // What the file holds is where undoing stops.
        struct Start { LineBook& book; ~Start() { book.last_ = book.state(); } } start{*this};
        std::ifstream input(file_);
        std::error_code error;
        if (!input) {
            damaged_ = std::filesystem::exists(file_, error);
            return !damaged_;
        }
        std::string head;
        if (!std::getline(input, head) || head != header) { damaged_ = true; return false; }
        for (std::string row; std::getline(input, row);) {
            if (row.empty()) continue;
            std::istringstream fields(row);
            if (row.starts_with(stepTag) || row.starts_with(orderTag) || row.starts_with(dropTag) || row.starts_with(noteTag)) {
                if (!loadPlan(fields)) damaged_ = true;
                continue;
            }
            const bool removal = row.starts_with(removeTag), addition = row.starts_with(addTag);
            std::string tag, id, original, words;
            if (removal || addition) fields >> tag;
            if (!(fields >> std::quoted(id) >> std::quoted(original)) || (!removal && !(fields >> std::quoted(words)))) {
                damaged_ = true;
                continue;
            }
            // The default was rewritten since: the edit moves with its id.
            const auto& all = lineCatalog();
            if (std::ranges::none_of(all, [&](const LineInfo& line) { return line.original == original; }))
                if (const auto found = std::ranges::find(all, id, &LineInfo::id); found != all.end()) original = found->original;
            if (removal) removals_[original] = id;
            else if (addition) added_.push_back({++lastAdded_, id, original, words});
            else edits_[original] = {id, words};
        }
        return !damaged_;
    }

    // Keeps the words and writes the file. Restoring is setting the original. False when the file could not be
    // written; the words are still used until the game closes, and retry() tries again.
    bool set(std::string_view original, std::string_view words)
    {
        std::lock_guard lock(mutex_);
        const std::string key(original);
        if (words == original || words.empty()) edits_.erase(key);
        else {
            const auto* line = findLine(original);
            edits_[key] = {line ? line->id : std::string{}, std::string(words)};
        }
        ++version_;
        return write();
    }
    bool restore(std::string_view original) { return set(original, {}); }
    bool restoreAll()
    {
        std::lock_guard lock(mutex_);
        edits_.clear();
        removals_.clear();
        added_.clear();
        clearPlan();
        ++version_;
        return write();
    }

    // Lines the player wants cut. He still says them; the mark is the request.
    bool mark(std::string_view original, bool remove)
    {
        std::lock_guard lock(mutex_);
        if (remove) {
            const auto* line = findLine(original);
            removals_[std::string(original)] = line ? line->id : std::string{};
        } else removals_.erase(std::string(original));
        ++version_;
        return write();
    }
    bool marked(std::string_view original) const
    {
        std::lock_guard lock(mutex_);
        return removals_.contains(std::string(original));
    }

    // ---- Lines the player added ---------------------------------------------------------
    // Each one follows a line of his. A lesson says the ones that follow its explanation.

    struct Added {
        unsigned number = 0;    // Names it until the game closes.
        std::string id, after;  // The line of his it follows: id and original text.
        std::string words;
        bool operator==(const Added&) const = default;
    };

    std::vector<Added> additions() const { std::lock_guard lock(mutex_); return added_; }

    // A new line after `original`: behind the added line `behind`, or straight after his. Returns its number.
    unsigned add(std::string_view original, std::string_view words, unsigned behind = 0)
    {
        std::lock_guard lock(mutex_);
        const auto* line = findLine(original);
        auto at = behind ? std::ranges::find(added_, behind, &Added::number) : added_.end();
        if (at != added_.end()) ++at;
        else at = std::ranges::find(added_, original, &Added::after);
        const unsigned number = ++lastAdded_;
        added_.insert(at, {number, line ? line->id : std::string{}, std::string(original), std::string(words)});
        ++version_;
        write();
        return number;
    }

    // No words takes the added line out again.
    bool setAdded(unsigned number, std::string_view words)
    {
        std::lock_guard lock(mutex_);
        const auto found = std::ranges::find(added_, number, &Added::number);
        if (found == added_.end()) return false;
        if (words.empty()) added_.erase(found);
        else found->words = words;
        ++version_;
        return write();
    }

    std::vector<std::string> addedAfter(std::string_view original) const
    {
        std::lock_guard lock(mutex_);
        std::vector<std::string> words;
        for (const auto& line : added_)
            if (line.after == original) words.push_back(line.words);
        return words;
    }

    // Whether these words are one of the player's own lines, which only a Windows voice can read.
    bool isAdded(std::string_view words) const
    {
        std::lock_guard lock(mutex_);
        return std::ranges::find(added_, words, &Added::words) != added_.end();
    }

    // ---- The player's plan for the steps --------------------------------------------------
    // Lessons do not follow it. It is what the player wants changed, kept until it is built.

    // The steps of a mechanic in the order the player wants, their new ones included.
    std::vector<std::string> steps(int mechanic) const
    {
        std::lock_guard lock(mutex_);
        return planned(mechanic);
    }

    // A new step behind `after`, or first. Returns its key.
    std::string addStep(int mechanic, std::string_view after)
    {
        std::lock_guard lock(mutex_);
        auto order = planned(mechanic);
        const unsigned number = ++lastStep_;
        const auto key = "new/" + std::to_string(number);
        newSteps_[key] = {mechanic, {}};
        auto at = std::ranges::find(order, after);
        order.insert(at == order.end() ? order.begin() : at + 1, key);
        order_[mechanic] = std::move(order);
        ++version_;
        write();
        return key;
    }

    // Takes a new step out again, with its name, note and lines.
    bool removeStep(const std::string& key)
    {
        std::lock_guard lock(mutex_);
        const auto found = newSteps_.find(key);
        if (found == newSteps_.end()) return false;
        const int mechanic = found->second.mechanic;
        newSteps_.erase(found);
        notes_.erase(key);
        std::erase_if(added_, [&](const Added& line) { return line.after == key; });
        if (auto order = order_.find(mechanic); order != order_.end()) std::erase(order->second, key);
        tidy(mechanic);
        ++version_;
        return write();
    }

    // Moves a step one place up (-1) or down (1).
    bool moveStep(int mechanic, std::string_view key, int by)
    {
        std::lock_guard lock(mutex_);
        auto order = planned(mechanic);
        const auto found = std::ranges::find(order, key);
        if (found == order.end()) return false;
        const auto to = (found - order.begin()) + by;
        if (to < 0 || to >= static_cast<std::ptrdiff_t>(order.size())) return false;
        std::iter_swap(found, order.begin() + to);
        order_[mechanic] = std::move(order);
        tidy(mechanic);
        ++version_;
        return write();
    }

    // The places of a mechanic's own steps have changed.
    bool reordered(int mechanic) const
    {
        std::lock_guard lock(mutex_);
        auto order = planned(mechanic);
        std::erase_if(order, [&](const std::string& key) { return newSteps_.contains(key); });
        return order != builtIn(mechanic);
    }

    bool drop(const std::string& key, bool remove)
    {
        std::lock_guard lock(mutex_);
        if (remove) dropped_.insert(key);
        else dropped_.erase(key);
        ++version_;
        return write();
    }
    bool dropped(const std::string& key) const { std::lock_guard lock(mutex_); return dropped_.contains(key); }

    // What the player wants done to a step. No words takes the note away.
    bool setNote(const std::string& key, std::string_view words)
    {
        std::lock_guard lock(mutex_);
        if (words.empty()) notes_.erase(key);
        else notes_[key] = words;
        ++version_;
        return write();
    }
    std::string note(const std::string& key) const
    {
        std::lock_guard lock(mutex_);
        const auto found = notes_.find(key);
        return found == notes_.end() ? std::string{} : found->second;
    }

    bool setStepName(const std::string& key, std::string_view name)
    {
        std::lock_guard lock(mutex_);
        const auto found = newSteps_.find(key);
        if (found == newSteps_.end()) return false;
        found->second.name = name;
        ++version_;
        return write();
    }
    std::string stepName(const std::string& key) const
    {
        std::lock_guard lock(mutex_);
        const auto found = newSteps_.find(key);
        return found == newSteps_.end() ? std::string{} : found->second.name;
    }

    // Every change can be taken back and put back, until the game closes.
    bool canUndo() const { std::lock_guard lock(mutex_); return !undo_.empty(); }
    bool canRedo() const { std::lock_guard lock(mutex_); return !redo_.empty(); }
    bool undo() { std::lock_guard lock(mutex_); return step(undo_, redo_); }
    bool redo() { std::lock_guard lock(mutex_); return step(redo_, undo_); }

    bool retry()
    {
        std::lock_guard lock(mutex_);
        return write();
    }

    bool saved() const { std::lock_guard lock(mutex_); return !dirty_; }
    bool damaged() const { std::lock_guard lock(mutex_); return damaged_; }
    std::size_t edits() const { std::lock_guard lock(mutex_); return edits_.size(); }
    std::size_t changes() const
    {
        std::lock_guard lock(mutex_);
        return edits_.size() + removals_.size() + added_.size() + newSteps_.size() + dropped_.size() + notes_.size() + order_.size();
    }
    unsigned version() const { std::lock_guard lock(mutex_); return version_; } // Goes up with every change.
    const std::filesystem::path& file() const { return file_; }                 // Set once, by load().

    // The player's version of the line catalog names `original`.
    std::optional<std::string> saidFor(std::string_view original) const
    {
        std::lock_guard lock(mutex_);
        const auto found = edits_.find(std::string(original));
        return found == edits_.end() ? std::nullopt : std::optional{found->second.words};
    }

    // The player's version of a line as it is about to be shown, with its measured number put back.
    std::optional<std::string> edit(std::string_view words) const
    {
        std::lock_guard lock(mutex_);
        if (edits_.empty() || words.empty()) return std::nullopt;
        if (const auto found = edits_.find(std::string(words)); found != edits_.end()) return found->second.words;
        std::string number;
        for (const auto& [original, mine] : edits_)
            if (original.find("%d") != std::string::npos && lineMatches(original, words, &number)) return withNumber(mine.words, number);
        return std::nullopt;
    }
    std::string shown(std::string_view words) const { return edit(words).value_or(std::string(words)); }

    // The player's version of the line a recording belongs to, made ready for a voice. Empty for his own lines.
    std::optional<std::string> forRecording(std::string_view recording) const
    {
        std::lock_guard lock(mutex_);
        if (edits_.empty()) return std::nullopt;
        for (const auto& [original, mine] : edits_) {
            const auto* line = findLine(original);
            if (text::voiced(original) == recording || (line && !line->spoken.empty() && text::voiced(line->spoken) == recording))
                return text::voiced(mine.words);
        }
        return std::nullopt;
    }

    // What he said lately, so the player can find a line without knowing where it lives. Newest first.
    void heard(std::string_view words)
    {
        const auto* line = findLine(words);
        if (!line && !isAdded(words)) return;
        const std::string said = line ? line->original : std::string(words);
        std::lock_guard lock(mutex_);
        std::erase(recent_, said);
        recent_.insert(recent_.begin(), said);
        if (recent_.size() > recentLines) recent_.pop_back();
        ++version_;
    }
    std::vector<std::string> recent() const { std::lock_guard lock(mutex_); return recent_; }

private:
    static constexpr const char* header = "AscendSenseiLines-v1";
    static constexpr const char* removeTag = "!remove ";
    static constexpr const char* addTag = "!add ";
    static constexpr const char* stepTag = "!step ";
    static constexpr const char* orderTag = "!order ";
    static constexpr const char* dropTag = "!drop ";
    static constexpr const char* noteTag = "!note ";
    struct Edit { std::string id, words; bool operator==(const Edit&) const = default; };
    struct NewStep { int mechanic = 0; std::string name; bool operator==(const NewStep&) const = default; };
    static constexpr std::size_t history = 100;

    static std::vector<std::string> builtIn(int mechanic)
    {
        std::vector<std::string> keys;
        for (const auto drill : drillsFor(static_cast<Mechanic>(mechanic))) keys.push_back(stepKey(drill));
        return keys;
    }

    std::vector<std::string> planned(int mechanic) const
    {
        const auto own = builtIn(mechanic);
        std::vector<std::string> all = own;
        for (const auto& [key, step] : newSteps_)
            if (step.mechanic == mechanic) all.push_back(key);
        std::vector<std::string> order;
        if (const auto found = order_.find(mechanic); found != order_.end())
            for (const auto& key : found->second)
                if (std::ranges::find(all, key) != all.end() && std::ranges::find(order, key) == order.end()) order.push_back(key);
        for (const auto& key : all)
            if (std::ranges::find(order, key) == order.end()) order.push_back(key);
        return order;
    }

    // An order that is the built-in one again is no change.
    void tidy(int mechanic)
    {
        if (planned(mechanic) == builtIn(mechanic)) order_.erase(mechanic);
    }

    void clearPlan()
    {
        newSteps_.clear();
        order_.clear();
        dropped_.clear();
        notes_.clear();
    }

    bool loadPlan(std::istringstream& fields)
    {
        std::string tag, key, words;
        int mechanic = 0;
        fields >> tag;
        if (tag == "!order") {
            if (!(fields >> mechanic) || mechanic < 0 || mechanic >= static_cast<int>(mechanicCount)) return false;
            auto& order = order_[mechanic];
            while (fields >> std::quoted(key)) order.push_back(key);
            return !order.empty();
        }
        if (!(fields >> std::quoted(key))) return false;
        if (tag == "!drop") { dropped_.insert(key); return true; }
        if (tag == "!step") {
            if (!(fields >> mechanic >> std::quoted(words)) || mechanic < 0 || mechanic >= static_cast<int>(mechanicCount)
                || !key.starts_with("new/")) return false;
            newSteps_[key] = {mechanic, words};
            lastStep_ = std::max(lastStep_, static_cast<unsigned>(std::strtoul(key.c_str() + 4, nullptr, 10)));
            return true;
        }
        if (!(fields >> std::quoted(words))) return false;
        notes_[key] = words;
        return true;
    }

    bool write()
    {
        if (auto now = state(); now != last_) {
            undo_.push_back(std::move(last_));
            if (undo_.size() > history) undo_.erase(undo_.begin());
            redo_.clear();
            last_ = std::move(now);
        }
        dirty_ = true;
        if (file_.empty()) return false;
        std::error_code error;
        if (damaged_ && std::filesystem::exists(file_, error)) {
            auto backup = file_;
            backup += ".bak";
            if (!std::filesystem::copy_file(file_, backup, std::filesystem::copy_options::overwrite_existing, error)) return false;
        }
        auto staged = file_;
        staged += ".tmp";
        std::ofstream output(staged, std::ios::trunc);
        output << header << '\n';
        for (const auto& [original, mine] : edits_)
            output << std::quoted(mine.id) << ' ' << std::quoted(original) << ' ' << std::quoted(mine.words) << '\n';
        for (const auto& [original, id] : removals_)
            output << removeTag << std::quoted(id) << ' ' << std::quoted(original) << '\n';
        for (const auto& line : added_)
            output << addTag << std::quoted(line.id) << ' ' << std::quoted(line.after) << ' ' << std::quoted(line.words) << '\n';
        for (const auto& [key, step] : newSteps_)
            output << stepTag << std::quoted(key) << ' ' << step.mechanic << ' ' << std::quoted(step.name) << '\n';
        for (const auto& [mechanic, order] : order_) {
            output << orderTag << mechanic;
            for (const auto& key : order) output << ' ' << std::quoted(key);
            output << '\n';
        }
        for (const auto& key : dropped_) output << dropTag << std::quoted(key) << '\n';
        for (const auto& [key, words] : notes_) output << noteTag << std::quoted(key) << ' ' << std::quoted(words) << '\n';
        output.close();
        if (!output) { std::filesystem::remove(staged, error); return false; }
        std::filesystem::rename(staged, file_, error);
        if (error) { std::filesystem::remove(staged, error); return false; }
        dirty_ = damaged_ = false;
        return true;
    }

    // Everything the player can change.
    struct State {
        std::map<std::string, Edit> edits;
        std::map<std::string, std::string> removals;
        std::vector<Added> added;
        std::map<std::string, NewStep> newSteps;
        std::map<int, std::vector<std::string>> order;
        std::set<std::string> dropped;
        std::map<std::string, std::string> notes;
        bool operator==(const State&) const = default;
    };
    State state() const { return {edits_, removals_, added_, newSteps_, order_, dropped_, notes_}; }
    bool step(std::vector<State>& from, std::vector<State>& to)
    {
        if (from.empty()) return false;
        to.push_back(state());
        last_ = std::move(from.back());
        from.pop_back();
        edits_ = last_.edits;
        removals_ = last_.removals;
        added_ = last_.added;
        newSteps_ = last_.newSteps;
        order_ = last_.order;
        dropped_ = last_.dropped;
        notes_ = last_.notes;
        ++version_;
        write();
        return true;
    }

    mutable std::mutex mutex_;
    State last_;
    std::vector<State> undo_, redo_;
    std::filesystem::path file_;
    std::map<std::string, Edit> edits_; // By original text.
    std::map<std::string, std::string> removals_; // Original text to id.
    std::vector<Added> added_;
    std::vector<std::string> recent_;
    std::map<std::string, NewStep> newSteps_;          // By key, "new/3".
    std::map<int, std::vector<std::string>> order_;    // Step keys by mechanic, only where they differ from the lesson.
    std::set<std::string> dropped_;
    std::map<std::string, std::string> notes_;         // By step key.
    unsigned lastStep_ = 0;
    unsigned version_ = 0, lastAdded_ = 0;
    bool dirty_ = false, damaged_ = false;
};

} // namespace ascend::lab
