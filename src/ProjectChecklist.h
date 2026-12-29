#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace training {

enum class ChecklistTarget { none, defense, offense, freeplay, benchmark, mechanicsLab, stats, settings, warmup,
                             shooting, doubleTaps, aerial, groundGame, aim };

struct ChecklistItem {
    std::string id;
    std::string title;
    std::string instructions;
    ChecklistTarget target = ChecklistTarget::none;
    // What Take me there selects on the page, as name and value. Unknown ones are ignored.
    std::vector<std::pair<std::string, std::string>> settings;
    bool completed = false;
    std::string comment;
    int minutes = 0; // Estimated test time. 0 is untagged and sorts last.
};

bool loadProjectChecklist(const std::filesystem::path& dataFolder, std::vector<ChecklistItem>& items,
                          std::string& error);
bool saveChecklistResponse(const std::filesystem::path& dataFolder, const ChecklistItem& item);
std::string trimChecklistComment(const std::string& comment);

} // namespace training
