#include "ProjectChecklist.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string_view>
#include <utility>
#include <windows.h>

namespace training {
namespace {

std::filesystem::path responsePath(const std::filesystem::path& dataFolder, const std::string& id)
{
    return dataFolder / "AscendChecklistResponses" / ("task-" + id + ".txt");
}

bool validId(std::string_view id)
{
    return !id.empty() && id.size() <= 80 && id.front() >= 'a' && id.front() <= 'z'
        && std::ranges::all_of(id, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        });
}

ChecklistTarget checklistTarget(std::string_view name)
{
    using Target = ChecklistTarget;
    static constexpr std::array targets{
        std::pair{"defense", Target::defense},
        std::pair{"offense", Target::offense},
        std::pair{"freeplay", Target::freeplay},
        std::pair{"benchmark", Target::benchmark},
        std::pair{"mechanics-lab", Target::mechanicsLab},
        std::pair{"stats", Target::stats},
        std::pair{"settings", Target::settings},
        std::pair{"warmup", Target::warmup},
        std::pair{"shooting", Target::shooting},
        std::pair{"double-taps", Target::doubleTaps},
        std::pair{"aerial", Target::aerial},
        std::pair{"ground-game", Target::groundGame},
        std::pair{"aim", Target::aim},
    };
    for (const auto& [key, target] : targets) {
        if (name == key) return target;
    }
    return Target::none;
}

bool loadResponse(const std::filesystem::path& dataFolder, ChecklistItem& item)
{
    const auto path = responsePath(dataFolder, item.id);
    std::error_code error;
    if (!std::filesystem::exists(path, error)) return !error;
    std::ifstream response(path);
    std::string status;
    if (!std::getline(response, status) || (status != "active" && status != "completed")) return false;
    item.completed = status == "completed";
    item.comment.assign(std::istreambuf_iterator<char>(response), {});
    return !response.bad();
}

} // namespace

std::string trimChecklistComment(const std::string& comment)
{
    const auto first = comment.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return comment.substr(first, comment.find_last_not_of(" \t\r\n") - first + 1);
}

bool loadProjectChecklist(const std::filesystem::path& dataFolder, std::vector<ChecklistItem>& items,
                          std::string& error)
{
    std::ifstream link(dataFolder / "AscendChecklistSource.txt");
    std::string source;
    if (!std::getline(link, source) || source.empty()) {
        error = "The project checklist is not linked. Run the developer checklist setup.";
        return false;
    }
    std::ifstream project(std::filesystem::u8path(source));
    if (!project) {
        error = "Couldn't open the project checklist. Check the project folder and reopen Checklist.";
        return false;
    }

    std::vector<ChecklistItem> loaded;
    error = "Couldn't read the project checklist. Check its item headings and IDs.";
    constexpr std::string_view idStart = "<!-- id: ";
    constexpr std::string_view idEnd = " -->";
    constexpr std::string_view targetStart = "<!-- target: ";
    constexpr std::string_view settingsStart = "<!-- settings: ";
    constexpr std::string_view minutesStart = "<!-- minutes: ";
    for (std::string line; std::getline(project, line);) {
        if (line.starts_with("## ")) {
            ChecklistItem item;
            item.title = trimChecklistComment(line.substr(3));
            if (item.title.empty() || !std::getline(project, line)
                || !line.starts_with(idStart) || !line.ends_with(idEnd)
                || line.size() < idStart.size() + idEnd.size()) return false;
            item.id = line.substr(idStart.size(), line.size() - idStart.size() - idEnd.size());
            if (!validId(item.id) || std::ranges::any_of(loaded, [&](const auto& other) { return other.id == item.id; }))
                return false;
            loaded.push_back(std::move(item));
        } else if (!loaded.empty() && line.starts_with(targetStart)) {
            if (!line.ends_with(idEnd) || line.size() < targetStart.size() + idEnd.size()) return false;
            const auto name = std::string_view(line).substr(targetStart.size(), line.size() - targetStart.size() - idEnd.size());
            loaded.back().target = checklistTarget(name);
        } else if (!loaded.empty() && line.starts_with(settingsStart) && line.ends_with(idEnd)
                   && line.size() >= settingsStart.size() + idEnd.size()) {
            // "mode=timed, difficulty=advanced"
            std::istringstream list(line.substr(settingsStart.size(), line.size() - settingsStart.size() - idEnd.size()));
            for (std::string entry; std::getline(list, entry, ',');) {
                entry = trimChecklistComment(entry);
                if (const auto at = entry.find('='); at != std::string::npos)
                    loaded.back().settings.emplace_back(entry.substr(0, at), entry.substr(at + 1));
            }
        } else if (!loaded.empty() && line.starts_with(minutesStart)) {
            // A malformed estimate leaves the item untagged; it never hides the checklist.
            int minutes = 0;
            std::from_chars(line.data() + minutesStart.size(), line.data() + line.size(), minutes);
            loaded.back().minutes = std::max(0, minutes);
        } else if (!loaded.empty() && !line.empty()) {
            auto& instructions = loaded.back().instructions;
            if (!instructions.empty()) instructions += '\n';
            instructions += line;
        }
    }
    if (project.bad() || !project.eof()) return false;
    for (auto& item : loaded) {
        if (item.instructions.empty()) return false;
        if (!loadResponse(dataFolder, item)) {
            error = "Couldn't read a saved response. Your feedback has been kept on disk.";
            return false;
        }
    }
    // Quickest first; untagged items keep their order at the end.
    std::ranges::stable_sort(loaded, {}, [](const ChecklistItem& item) {
        return item.minutes ? item.minutes : std::numeric_limits<int>::max();
    });
    items = std::move(loaded);
    error.clear();
    return true;
}

bool saveChecklistResponse(const std::filesystem::path& dataFolder, const ChecklistItem& item)
{
    if (!validId(item.id)) return false;
    const auto path = responsePath(dataFolder, item.id);
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    auto staged = path;
    staged += "." + std::to_string(GetCurrentProcessId()) + ".tmp";
    std::ofstream response(staged, std::ios::trunc);
    response << (item.completed ? "completed\n" : "active\n") << item.comment;
    response.close();
    if (response && MoveFileExW(staged.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    std::filesystem::remove(staged, error);
    return false;
}

} // namespace training
