// Loading and saving settings. Included by AscendTraining.cpp.

void AscendTraining::LoadSettings()
{
    const auto dataFolder = gameWrapper->GetDataFolder();
    const auto userFolder = training::playtestBuild ? dataFolder / "AscendPlaytest" : dataFolder;
    if (training::playtestBuild) {
        std::error_code ec;
        std::filesystem::create_directories(userFolder, ec);
    }
    settingsPath_ = userFolder / "AscendTraining-settings.txt";
    if (!training::playtestBuild && !std::filesystem::exists(settingsPath_)) {
        const auto legacySettings = dataFolder / "RLPowerShots-settings.txt";
        if (std::filesystem::exists(legacySettings)) {
            std::error_code ec;
            std::filesystem::copy_file(legacySettings, settingsPath_, std::filesystem::copy_options::skip_existing, ec);
        }
    }
    std::ifstream file(settingsPath_);
    int version = -1;
    bool hud = true;
    if (file >> version >> hud) {
        if (version == 0 || version == 1) {
            // Version 0.1 stores the blocker toggle before the HUD setting.
            settings_.showBallSpeed = hud;
            settings_.difficulty = version == 1 ? training::Difficulty::medium : training::Difficulty::fullGoal;
        } else if (version >= 2) {
            std::size_t preset = 0;
            if (file >> preset && preset < training::difficultyNames.size()) {
                settings_ = Settings{};
                settings_.showBallSpeed = hud;
                settings_.difficulty = static_cast<training::Difficulty>(preset);
                int tier;
                if (version >= 3 && file >> tier && tier >= 0 && tier < 3) {
                    settings_.tier = tier;
                }
                int appearance;
                if (version >= 4 && file >> appearance) {
                    if (version < 10) {
                        const auto migrated = training::migrateMenuTheme(appearance);
                        settings_.accent = migrated.accent;
                    }
                }
                int color;
                if (version >= 5 && file >> color) {
                    // Old Green and Red presets migrate to Cyan.
                    if (version < 7 && color > 3) --color;
                    if (version < 8 && color > 2) --color;
                    if (color >= 0 && color < static_cast<int>(training::blockerColors.size())) {
                        settings_.blockerColor = color;
                    }
                }
                bool enabled;
                if (version >= 6) file >> enabled; // Legacy optional shot timer.
                if (version >= 7 && file >> enabled) settings_.trainingTimer = enabled;
                if (version >= 9) {
                    int corner;
                    if (file >> corner && corner >= 0 && corner < static_cast<int>(training::hudCornerNames.size())) {
                        settings_.hudCorner = static_cast<training::HudCorner>(corner);
                    }
                    int key;
                    if (file >> key && key >= 0 && key < static_cast<int>(training::menuKeys.size())) {
                        settings_.menuKey = key;
                    }
                    int button;
                    if (file >> button && button >= 0 && button < static_cast<int>(training::controllerButtons.size())) {
                        settings_.controllerButton = version < 14 && button == 0 ? training::defaultControllerButton : button;
                    }
                }
                int accent;
                if (version >= 10 && file >> accent && accent >= 0 && accent < static_cast<int>(training::accentNames.size())) {
                    settings_.accent = accent;
                }
                int mode;
                if (version >= 11 && file >> mode && mode >= 0 && mode <= 3) settings_.mode = mode;
                if (version >= 12) file >> settings_.allowBounces;
                int key, button;
                if (version >= 13 && file >> key >> button && key >= 0 && key < training::menuKeys.size() && button >= 0 && button < training::controllerButtons.size()) {
                    settings_.restartKey = key;
                    settings_.restartButton = button;
                }
                // Keep the legacy mute field for older version-14 readers.
                bool menuSounds;
                if (version >= 14 && file >> menuSounds) {
                    settings_.menuVolume = menuSounds ? menuVolumeDefault_ : 0;
                    int volume;
                    if (file >> volume) settings_.menuVolume = std::clamp(volume, 0, 100);
                    unsigned favorites;
                    if (file >> favorites) settings_.favorites = favorites & (version >= 44 ? 0xffffu : version >= 43 ? 0x7fffu : version >= 39 ? 0x3fffu : version >= 24 ? 0x1fffu : version >= 17 ? 0xffu : version >= 16 ? 0x3fu : 0x0fu);
                    if (version >= 15) {
                        int moving = 0;
                        if (file >> moving && moving >= 0 && moving <= 3) {
                            settings_.movingBarrier = static_cast<training::MovingBarrierMode>(moving);
                        }
                        const int boostCount = version >= 17 ? 6 : 4;
                        for (int i = 0; i < boostCount; ++i) {
                            bool unlim = true, real = false;
                            if (file >> unlim >> real) {
                                settings_.unlimitedBoost[i] = unlim;
                                settings_.realisticBoost[i] = real;
                            }
                        }
                    }
                    if (version >= 16) {
                        const std::size_t blockCount = version >= 19 ? 6 : 4;
                        for (std::size_t i = 0; i < blockCount; ++i) {
                            auto& block = settings_.warmupBlocks[i];
                            int target = 0, bTier = 0, mins = 2;
                            bool en = true;
                            if (file >> target >> bTier >> mins >> en) {
                                block.target = std::clamp(target, 0, 5);
                                block.tier = std::clamp(bTier, 0, block.target >= 4 ? 7 : 2);
                                block.minutes = en ? std::clamp(mins, 1, 15) : 0;
                                block.enabled = en;
                            }
                        }
                    }
                    if (version >= 17) {
                        int gRank = 3, mRank = 3;
                        if (file >> gRank >> mRank) {
                            settings_.groundRank = std::clamp(gRank, 0, 7);
                            settings_.matchFlowRank = std::clamp(mRank, 0, 7);
                        }
                    }
                    if (version >= 18) {
                        int dTier = 0;
                        if (file >> dTier) settings_.defenseTier = std::clamp(dTier, 0, 2);
                    }
                    if (version >= 20) {
                        int mins = 5;
                        bool legacyFinishShot = true;
                        if (file >> mins >> legacyFinishShot) {
                            settings_.timedMinutes = training::clampTimedMinutes(mins);
                        }
                    }
                    if (version >= 21) {
                        for (auto& block : std::span(settings_.warmupBlocks).first<6>()) {
                            file >> block.allowBounces >> block.unlimitedBoost >> block.realisticBoost;
                        }
                        file >> std::quoted(settings_.warmupPresetName) >> settings_.hasWarmupPreset;
                        for (auto& block : std::span(settings_.warmupPresetBlocks).first<6>()) {
                            int target = 0, tier = 0, mins = 1;
                            bool enabled = false;
                            if (file >> target >> tier >> mins >> enabled >> block.allowBounces
                                     >> block.unlimitedBoost >> block.realisticBoost) {
                                block.target = std::clamp(target, 0, 5);
                                block.tier = std::clamp(tier, 0, block.target >= 4 ? 7 : 2);
                                block.minutes = enabled ? std::clamp(mins, 1, 15) : 0;
                                block.enabled = enabled;
                            }
                        }
                    } else {
                        for (auto& block : std::span(settings_.warmupBlocks).first<6>()) {
                            const int target = std::clamp(block.target, 0, 5);
                            block.allowBounces = settings_.allowBounces;
                            block.unlimitedBoost = settings_.unlimitedBoost[target];
                            block.realisticBoost = settings_.realisticBoost[target];
                        }
                    }
                }
            }
        }
    }
    settings_.shootingOptions.fill({settings_.difficulty, settings_.movingBarrier, settings_.tier,
        settings_.mode, settings_.timedMinutes, settings_.allowBounces});
    if (version >= 22) {
        int exercise = 0;
        auto options = settings_.shootingOptions;
        if (file >> exercise) {
            for (auto& entry : options) {
                int difficulty, moving;
                bool legacyTimer;
                if (!(file >> difficulty >> moving >> entry.tier >> entry.mode >> entry.timedMinutes
                           >> entry.allowBounces >> legacyTimer)) break;
                entry.difficulty = static_cast<training::Difficulty>(std::clamp(difficulty, 0, 3));
                entry.movingBarrier = static_cast<training::MovingBarrierMode>(std::clamp(moving, 0, 3));
                entry.tier = std::clamp(entry.tier, 0, 2);
                entry.mode = std::clamp(entry.mode, 0, 3);
                entry.timedMinutes = training::clampTimedMinutes(entry.timedMinutes);
            }
            if (file) {
                settings_.shootingOptions = options;
                settings_.applyShootingOptions(static_cast<training::Exercise>(std::clamp(exercise, 0, 2)));
            }
        }
    }
    bool completeRoutineList = false;
    if (version >= 23 && file) {
        const auto readOptions = [&file](training::WarmupBlock& block) {
            int barrier, movement, mode;
            if (!(file >> barrier >> movement >> mode)) return false;
            block.barrier = static_cast<training::Difficulty>(std::clamp(barrier, 0, 3));
            block.movingBarrier = static_cast<training::MovingBarrierMode>(std::clamp(movement, 0, 3));
            block.playMode = std::clamp(mode, 0, 3);
            return true;
        };
        for (auto& block : std::span(settings_.warmupBlocks).first<6>()) readOptions(block);
        unsigned count = 0;
        if (file >> count) {
            for (unsigned i = 0; i < std::min(count, 24u); ++i) {
                training::WarmupRoutine routine;
                if (!(file >> std::quoted(routine.name))) break;
                for (auto& block : std::span(routine.blocks).first<6>()) {
                    if (!(file >> block.target >> block.tier >> block.minutes >> block.enabled
                               >> block.allowBounces >> block.unlimitedBoost >> block.realisticBoost)
                        || !readOptions(block)) break;
                    block.target = std::clamp(block.target, 0, 5);
                    block.tier = std::clamp(block.tier, 0, block.target >= 4 ? 7 : 2);
                    block.minutes = block.enabled ? std::clamp(block.minutes, 1, 15) : 0;
                }
                if (!file) break;
                if (!routine.name.empty()) settings_.warmupRoutines.push_back(std::move(routine));
            }
            completeRoutineList = settings_.warmupRoutines.size() == count;
        }
    }
    if (version >= 24 && file && completeRoutineList) {
        int mode, minutes, barrier, movement;
        auto draft = training::freeplayWarmupBlock;
        auto routines = settings_.warmupRoutines;
        const auto readBlock = [&file](training::WarmupBlock& block) {
            int minutes, barrier, movement;
            if (!(file >> minutes >> barrier >> movement)) return;
            block.minutes = std::clamp(minutes, 0, 15);
            block.enabled = block.minutes > 0;
            block.barrier = static_cast<training::Difficulty>(std::clamp(barrier, 0, 3));
            block.movingBarrier = static_cast<training::MovingBarrierMode>(std::clamp(movement, 0, 3));
        };
        if (file >> mode >> minutes >> barrier >> movement) {
            readBlock(draft);
            for (auto& routine : routines) readBlock(routine.blocks[6]);
            if (file) {
                settings_.freeplayOptions = {static_cast<training::freeplay::Mode>(std::clamp(mode, 0, 1)),
                    training::freeplay::clampMinutes(minutes), static_cast<training::Difficulty>(std::clamp(barrier, 0, 3)),
                    static_cast<training::MovingBarrierMode>(std::clamp(movement, 0, 3))};
                settings_.warmupBlocks[6] = draft;
                settings_.warmupRoutines = std::move(routines);
            }
        }
    }
    if (version >= 25 && file && completeRoutineList) {
        auto routines = settings_.warmupRoutines;
        int recent = -1;
        file >> recent;
        for (auto& routine : routines) file >> routine.favorite;
        if (file) {
            settings_.lastWarmupRoutine = recent >= 0 && static_cast<std::size_t>(recent) < routines.size() ? recent : -1;
            settings_.warmupRoutines = std::move(routines);
        }
    }
    if (version >= 26 && file) {
        std::string arena;
        bool regularOnly = false; // The old "Standard arenas only". Both map filters start ticked instead.
        std::size_t count = 0;
        if (file >> std::quoted(arena) >> regularOnly >> count && count <= 512) {
            std::vector<std::string> favorites(count);
            for (auto& id : favorites) file >> std::quoted(id);
            if (file) {
                settings_.freeplayArena = std::move(arena);
                settings_.favoriteArenas = std::move(favorites);
            }
        }
    }
    if (version >= 27 && file) {
        std::size_t count = 0;
        if (file >> count && count <= 128) {
            std::vector<std::string> recent(count);
            for (auto& id : recent) file >> std::quoted(id);
            if (file) settings_.recentArenas = std::move(recent);
        }
    }
    if (version >= 28 && file) {
        int speed = 100;
        if (file >> speed) settings_.freeplaySpeedPercent = std::clamp(speed, 25, 100);
        bool random = false, lastRandom = false;
        if (file >> random >> lastRandom) {
            settings_.freeplayRandomFavorite = random;
            settings_.lastFreeplayRandomFavorite = lastRandom;
        }
    }
    if (version >= 29 && file) {
        int filter = 0;
        if (file >> filter) settings_.aerialSetups = training::decodeAerialSetups(filter);
    }
    if (version >= 30 && file) {
        // The removed Freeplay rewind and checkpoint binds still hold their place in the file.
        int unused = 0;
        for (int i = 0; i < 4; ++i) file >> unused;
        bool legacyHomeRows = false;
        file >> legacyHomeRows;
        bool variance = true;
        if (file >> variance) settings_.shotVariance = variance ? 100 : 0;
        // Two places that held a removed switch and volume, then the button prompts.
        bool removedSwitch = false;
        int removedVolume = 0;
        if (file >> removedSwitch >> removedVolume) {
            if (int prompts = -1; file >> prompts) settings_.labPrompts = std::clamp(prompts, -1, 1);
        }
    }
    if (version >= 31 && file) {
        const auto readRgb = [&](training::CustomColor& themeColor) {
            training::CustomColor saved;
            if (file >> saved.enabled >> saved.r >> saved.g >> saved.b) {
                saved.r = std::clamp(saved.r, 0, 255);
                saved.g = std::clamp(saved.g, 0, 255);
                saved.b = std::clamp(saved.b, 0, 255);
                themeColor = saved;
            }
        };
        readRgb(settings_.customAccent);
        readRgb(settings_.customBlockerColor);
    }
    const auto rememberSavedColor = [&](const training::CustomColor& color) {
        if (!color.enabled) return;
        const auto sameRgb = [&](const training::CustomColor& existing) {
            return existing.r == color.r && existing.g == color.g && existing.b == color.b;
        };
        if (std::ranges::none_of(settings_.savedCustomColors, sameRgb))
            settings_.savedCustomColors.push_back({true, color.r, color.g, color.b});
    };
    if (version >= 32 && file) {
        std::size_t savedColorCount = 0;
        if (file >> savedColorCount) {
            savedColorCount = std::min<std::size_t>(savedColorCount, 64);
            settings_.savedCustomColors.clear();
            for (std::size_t i = 0; i < savedColorCount; ++i) {
                int r = 0, g = 0, b = 0;
                if (!(file >> r >> g >> b)) break;
                rememberSavedColor({true, std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255)});
            }
        }
    } else {
        rememberSavedColor(settings_.customAccent);
    }
    if (version >= 33 && file) {
        bool christmas = false;
        if (file >> christmas) settings_.christmasTheme = christmas;
    }
    if (version >= 34 && file) {
        int mode = 0, difficulty = 0, boost = 0;
        std::string arena;
        std::size_t count = 0;
        if (file >> mode >> difficulty >> boost >> std::quoted(arena)) {
            settings_.ringsOptions = {static_cast<training::rings::Mode>(mode == 3 ? 0 : std::clamp(mode, 0, 2)),
                static_cast<training::rings::Difficulty>(std::clamp(difficulty, 0, 2)),
                static_cast<training::rings::Boost>(std::clamp(boost, 0, 1))};
            // Version 34 offered custom map files, since dropped for the sky over the regular arenas.
            if (!arena.empty() && _strnicmp(arena.c_str(), "AscendRings_", 12) != 0
                && arena.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == std::string::npos)
                settings_.ringsArena = arena;
        }
        if (file >> count && count <= 64) {
            std::vector<std::string> ids(count);
            for (auto& id : ids) file >> std::quoted(id);
            if (file) settings_.ringsRecentArenas = std::move(ids);
        }
        training::rings::RingColor color;
        if (file >> color.followMenu >> color.r >> color.g >> color.b)
            settings_.ringColor = {color.followMenu, std::clamp(color.r, 0, 255), std::clamp(color.g, 0, 255), std::clamp(color.b, 0, 255)};
        if (bool random = false; file >> random) settings_.ringsRandomFavorite = random;
        int defenseMode, focus;
        if (file >> defenseMode >> focus) {
            settings_.defenseMode = std::clamp(defenseMode, 0, 1);
            settings_.defenseFocus = focus >= 0 && focus <= 4 ? focus : 0;
        }
    }
    if (version >= 35 && file) {
        bool animations = true;
        if (file >> animations) settings_.menuAnimations = animations;
    }
    if (version >= 36 && file) {
        if (int strength; file >> strength) settings_.shotVariance = std::clamp(strength, 0, 100);
    }
    if (version >= 37 && file) {
        int speed = 100;
        bool guide = false;
        if (file >> speed >> guide) {
            settings_.ringsOptions.speed = training::rings::nearestSpeed(speed);
            settings_.ringsStickGuide = guide;
        }
    }
    if (version >= 38 && file) {
        int size = 2, rank = 3;
        std::string arena;
        bool random = false;
        if (file >> size >> rank >> std::quoted(arena) >> random) {
            settings_.botMatchSize = std::clamp(size, 1, 3);
            settings_.botMatchRank = std::clamp(rank, 0, training::bot_match::topRank);
            if (training::bot_match::validMap(arena)) settings_.botMatchArena = arena;
            settings_.botMatchRandomFavorite = random;
        }
    }
    if (version >= 39 && file) {
        bool wall = false;
        std::string ground, onWall;
        if (file >> wall >> std::quoted(ground) >> std::quoted(onWall)) {
            // Saved while there were two lists, Ground and Wall. The layout stays, so other builds still read the file.
            settings_.freestyleSetup = wall ? onWall : ground;
        }
    }
    if (version >= 40 && file) {
        bool hints = false;
        if (file >> hints) settings_.shotHints = false; // Hints disabled for now.
    }
    if (version >= 41 && file) {
        int key = -1, button = 0;
        if (file >> key >> button) {
            settings_.mirrorKey = key >= 0 && key < static_cast<int>(training::menuKeys.size()) ? key : -1;
            settings_.mirrorButton = button >= 0 && button < static_cast<int>(training::controllerButtons.size()) ? button : 0;
        }
    }
    // Optional tail keeps the existing settings file readable by earlier builds.
    int liveFocus = 0;
    if (version >= 41 && file >> liveFocus) settings_.defenseLiveFocus = std::clamp(liveFocus, 0, 3);
    // Two builds wrote different version 42 tails: one the Rings maps, the other the added Warmup blocks. The Rings maps
    // open with a count and quoted names, the blocks with the number of the first one, which is 7.
    settings_.ringsFavoriteArenas = settings_.favoriteArenas;
    bool blocksOnly = false;
    if (version == 42 && file) {
        const auto tail = file.tellg();
        int first = 0;
        std::string next;
        blocksOnly = file >> first >> next && first == 7 && next.front() != '"';
        file.clear();
        file.seekg(tail);
    }
    // Rings' own favorites, seeded from the ones it shared with Freeplay, and each picker's map filter.
    if (std::size_t count = 0; version >= 42 && !blocksOnly && file >> count && count <= 512) {
        std::vector<std::string> favorites(count);
        for (auto& id : favorites) file >> std::quoted(id);
        MapFilter freeplay, rings;
        if (file >> freeplay.standard >> freeplay.special >> rings.standard >> rings.special) {
            settings_.ringsFavoriteArenas = std::move(favorites);
            settings_.freeplayMaps = freeplay;
            settings_.ringsMaps = rings;
        }
    }
    if ((version >= 43 || blocksOnly) && file) {
        const auto readExtra = [&file](training::WarmupBlock& block, int expectedTarget) {
            int target = expectedTarget, tier = 0, minutes = 0, barrier = 0, movement = 0, playMode = 0;
            bool enabled = false, allowBounces = true, unlimitedBoost = true, realisticBoost = false;
            if (!(file >> target >> tier >> minutes >> enabled >> allowBounces >> unlimitedBoost >> realisticBoost
                       >> barrier >> movement >> playMode)) return false;
            block.target = expectedTarget;
            const int maxTier = expectedTarget == 9 ? 7
                : expectedTarget == 8 ? static_cast<int>(training::benchmark::maximumSaved) : 2;
            block.tier = std::clamp(tier, 0, maxTier);
            block.enabled = enabled && minutes > 0;
            block.minutes = block.enabled ? std::clamp(minutes, 1, 15) : 0;
            block.allowBounces = allowBounces;
            block.unlimitedBoost = unlimitedBoost;
            block.realisticBoost = realisticBoost;
            block.barrier = static_cast<training::Difficulty>(std::clamp(barrier, 0, 3));
            block.movingBarrier = static_cast<training::MovingBarrierMode>(std::clamp(movement, 0, 3));
            block.playMode = std::clamp(playMode, 0, expectedTarget == training::aimWarmupTarget ? 1 : 3);
            if (std::string map; expectedTarget == training::workshopWarmupTarget) {
                if (!(file >> std::quoted(map))) return false;
                block.setMap(map == training::workshopRandomFavorite || ascend::workshop::validId(map) ? map : std::string{});
            }
            return true;
        };
        const int lastTarget = blocksOnly ? training::workshopWarmupTarget
            : version == 43 ? training::aimWarmupTarget : training::warmupTargetCount;
        for (int i = 7; i < lastTarget; ++i)
            if (!readExtra(settings_.warmupBlocks[static_cast<std::size_t>(i)], i)) break;
        for (int i = 7; i < lastTarget; ++i)
            if (!readExtra(settings_.warmupPresetBlocks[static_cast<std::size_t>(i)], i)) break;
        for (auto& routine : settings_.warmupRoutines)
            for (int i = 7; i < lastTarget; ++i)
                if (!readExtra(routine.blocks[static_cast<std::size_t>(i)], i)) break;
        std::string map;
        int sort = 0;
        std::size_t count = 0;
        if (!blocksOnly && file >> std::quoted(map) >> sort >> count && count <= 512) {
            std::vector<std::string> favorites(count);
            for (auto& id : favorites) file >> std::quoted(id);
            if (file) {
                std::erase_if(favorites, [](const auto& id) { return !ascend::workshop::validId(id); });
                settings_.workshopMap = ascend::workshop::validId(map) ? map : std::string{};
                settings_.workshopSort = std::clamp(sort, 0, ascend::workshop::sortCount - 1);
                settings_.workshopFavorites = std::move(favorites);
            }
        }
    }
    if (version >= 44) settings_.aim = training::aim::read(file);
    if (int key = 0, button = 0; version >= 45 && file >> key >> button) {
        if (key >= 0 && key < static_cast<int>(training::menuKeys.size())) settings_.markKey = key;
        if (button >= 0 && button < static_cast<int>(training::controllerButtons.size())) settings_.markButton = button;
    }
    if (version >= 46) {
        const auto readPlaces = [&file](auto& blocks) {
            for (auto& block : blocks)
                if (int place = 0; file >> place) block.position = std::clamp(place, 0, training::warmupTargetCount - 1);
        };
        readPlaces(settings_.warmupBlocks);
        readPlaces(settings_.warmupPresetBlocks);
        for (auto& routine : settings_.warmupRoutines) readPlaces(routine.blocks);
        if (int speed = 0; file >> speed)
            settings_.minShotSpeed = std::ranges::find(training::minShotSpeeds, speed) != training::minShotSpeeds.end() ? speed : 0;
    }
    if (settings_.warmupRoutines.empty() && settings_.hasWarmupPreset) {
        settings_.warmupRoutines.push_back({settings_.warmupPresetName.empty() ? "My Warmup" : settings_.warmupPresetName,
                                           settings_.warmupPresetBlocks});
    }
    std::ifstream records(settingsPath_.parent_path() / "BetterTraining-records.txt");
    std::string recordLine;
    const auto readRecord = [this](const std::string& line, int tier, int barrier) {
            std::istringstream row(line);
            row >> progress_.bestStreak[tier][barrier] >> progress_.legacyTimedBest[tier][barrier];
            if (!(row >> progress_.bestTimeAttack[tier][barrier] >> progress_.bestSurvival[tier][barrier])) {
                progress_.bestTimeAttack[tier][barrier] = 0;
                progress_.bestSurvival[tier][barrier] = 0;
            }
            row >> progress_.bestTime[tier][barrier];
            row >> progress_.bestTimeAttackDuration[tier][barrier] >> progress_.bestSurvivalDuration[tier][barrier];
    };
    for (int tier = 0; tier < training::recordTierCount && std::getline(records, recordLine); ++tier) {
        for (int barrier = 0; barrier < 4; ++barrier) {
            if (barrier > 0 && !std::getline(records, recordLine)) break;
            readRecord(recordLine, tier, barrier);
        }
    }
    // The targets' rows come after all the barriers'.
    for (int tier = 0; tier < training::recordTierCount; ++tier)
        for (int slot = 4; slot < training::goalSlots; ++slot)
            if (std::getline(records, recordLine)) readRecord(recordLine, tier, slot);
    // Targets saved while the drills still offered them come back as open goals.
    training::keepGoalSetting(settings_.difficulty, settings_.movingBarrier);
    training::keepGoalSetting(settings_.freeplayOptions.barrier, settings_.freeplayOptions.movement);
    for (auto& block : settings_.warmupBlocks) training::keepGoalSetting(block.barrier, block.movingBarrier);
    for (auto& routine : settings_.warmupRoutines)
        for (auto& block : routine.blocks) training::keepGoalSetting(block.barrier, block.movingBarrier);
    savedSettings_ = settings_;
}

void AscendTraining::SaveSettings(const Settings& settings)
{
    training::perf::Scope profile("SaveSettings");
    if (settings == savedSettings_ && !settingsSaveFailed_) return;
    saveWriter_.enqueue(training::SaveFile::settings, settingsPath_, [settings](std::ostream& file) {
        file << 46 << ' ' << settings.showBallSpeed << ' ' << static_cast<int>(settings.difficulty)
             << ' ' << settings.tier << ' ' << training::defaultAppearance << ' ' << settings.blockerColor
             << ' ' << true << ' ' << settings.trainingTimer << ' ' << static_cast<int>(settings.hudCorner)
             << ' ' << settings.menuKey << ' ' << settings.controllerButton << ' ' << settings.accent << ' ' << settings.mode << ' ' << settings.allowBounces << ' ' << settings.restartKey << ' ' << settings.restartButton
             << ' ' << (settings.menuVolume > 0) << ' ' << settings.menuVolume << ' ' << settings.favorites
             << ' ' << static_cast<int>(settings.movingBarrier);
        for (int i = 0; i < 6; ++i) {
            file << ' ' << settings.unlimitedBoost[i] << ' ' << settings.realisticBoost[i];
        }
        for (const auto& block : std::span(settings.warmupBlocks).first<6>()) {
            file << ' ' << block.target << ' ' << block.tier << ' ' << block.minutes << ' ' << block.enabled;
        }
        file << ' ' << settings.groundRank << ' ' << settings.matchFlowRank << ' ' << settings.defenseTier
             << ' ' << settings.timedMinutes << ' ' << true; // Retain the legacy v20 setting slot.
        for (const auto& block : std::span(settings.warmupBlocks).first<6>())
            file << ' ' << block.allowBounces << ' ' << block.unlimitedBoost << ' ' << block.realisticBoost;
        file << ' ' << std::quoted(settings.warmupPresetName) << ' ' << settings.hasWarmupPreset;
        for (const auto& block : std::span(settings.warmupPresetBlocks).first<6>())
            file << ' ' << block.target << ' ' << block.tier << ' ' << block.minutes << ' ' << block.enabled
                 << ' ' << block.allowBounces << ' ' << block.unlimitedBoost << ' ' << block.realisticBoost;
        auto profiles = settings;
        profiles.rememberShootingOptions();
        file << ' ' << settings.exerciseIndex();
        for (const auto& entry : profiles.shootingOptions)
            file << ' ' << static_cast<int>(entry.difficulty) << ' ' << static_cast<int>(entry.movingBarrier)
                 << ' ' << entry.tier << ' ' << entry.mode << ' ' << entry.timedMinutes
                 << ' ' << entry.allowBounces << ' ' << true;
        const auto writeOptions = [&file](const training::WarmupBlock& block) {
            file << ' ' << static_cast<int>(block.barrier) << ' ' << static_cast<int>(block.movingBarrier)
                 << ' ' << block.playMode;
        };
        for (const auto& block : std::span(settings.warmupBlocks).first<6>()) writeOptions(block);
        file << ' ' << settings.warmupRoutines.size();
        for (const auto& routine : settings.warmupRoutines) {
            file << ' ' << std::quoted(routine.name);
            for (const auto& block : std::span(routine.blocks).first<6>()) {
                file << ' ' << block.target << ' ' << block.tier << ' ' << block.minutes << ' ' << block.enabled
                     << ' ' << block.allowBounces << ' ' << block.unlimitedBoost << ' ' << block.realisticBoost;
                writeOptions(block);
            }
        }
        const auto& options = settings.freeplayOptions;
        file << ' ' << static_cast<int>(options.mode) << ' ' << options.minutes
             << ' ' << static_cast<int>(options.barrier) << ' ' << static_cast<int>(options.movement);
        const auto writeBlock = [&file](const training::WarmupBlock& block) {
            file << ' ' << block.minutes << ' ' << static_cast<int>(block.barrier)
                 << ' ' << static_cast<int>(block.movingBarrier);
        };
        writeBlock(settings.warmupBlocks[6]);
        for (const auto& routine : settings.warmupRoutines) writeBlock(routine.blocks[6]);
        file << ' ' << settings.lastWarmupRoutine;
        for (const auto& routine : settings.warmupRoutines) file << ' ' << routine.favorite;
        file << ' ' << std::quoted(settings.freeplayArena) << ' ' << !settings.freeplayMaps.special
             << ' ' << settings.favoriteArenas.size();
        for (const auto& arena : settings.favoriteArenas) file << ' ' << std::quoted(arena);
        file << ' ' << settings.recentArenas.size();
        for (const auto& arena : settings.recentArenas) file << ' ' << std::quoted(arena);
        file << ' ' << settings.freeplaySpeedPercent << ' ' << settings.freeplayRandomFavorite
             << ' ' << settings.lastFreeplayRandomFavorite << ' ' << training::encodeAerialSetups(settings.aerialSetups)
             << " -1 4 -1 1" // Where the removed Freeplay rewind and checkpoint binds were.
             << ' ' << false << ' ' << (settings.shotVariance > 0) // Retain the old Home rows and variance slots.
             << " 0 80 " // Where a removed switch and volume were.
             << settings.labPrompts;
        for (const auto color : {settings.customAccent, settings.customBlockerColor})
            file << ' ' << color.enabled << ' ' << color.r << ' ' << color.g << ' ' << color.b;
        file << ' ' << settings.savedCustomColors.size();
        for (const auto& color : settings.savedCustomColors)
            file << ' ' << color.r << ' ' << color.g << ' ' << color.b;
        file << ' ' << settings.christmasTheme;
        const auto& rings = settings.ringsOptions;
        file << ' ' << static_cast<int>(rings.mode) << ' ' << static_cast<int>(rings.difficulty) << ' ' << static_cast<int>(rings.boost)
             << ' ' << std::quoted(settings.ringsArena);
        file << ' ' << settings.ringsRecentArenas.size();
        for (const auto& arena : settings.ringsRecentArenas) file << ' ' << std::quoted(arena);
        file << ' ' << settings.ringColor.followMenu << ' ' << settings.ringColor.r << ' ' << settings.ringColor.g << ' ' << settings.ringColor.b
             << ' ' << settings.ringsRandomFavorite << ' ' << settings.defenseMode << ' ' << settings.defenseFocus
             << ' ' << settings.menuAnimations << ' ' << settings.shotVariance
             << ' ' << rings.speed << ' ' << settings.ringsStickGuide
             << ' ' << settings.botMatchSize << ' ' << settings.botMatchRank << ' ' << std::quoted(settings.botMatchArena)
             << ' ' << settings.botMatchRandomFavorite
             << ' ' << false << ' ' << std::quoted(settings.freestyleSetup) << ' ' << std::quoted(std::string{})
             << ' ' << settings.shotHints << ' ' << settings.mirrorKey << ' ' << settings.mirrorButton << ' ' << settings.defenseLiveFocus;
        file << ' ' << settings.ringsFavoriteArenas.size();
        for (const auto& arena : settings.ringsFavoriteArenas) file << ' ' << std::quoted(arena);
        file << ' ' << settings.freeplayMaps.standard << ' ' << settings.freeplayMaps.special
             << ' ' << settings.ringsMaps.standard << ' ' << settings.ringsMaps.special;
        const auto writeExtra = [&file](const training::WarmupBlock& block) {
            file << ' ' << block.target << ' ' << block.tier << ' ' << block.minutes << ' ' << block.enabled
                 << ' ' << block.allowBounces << ' ' << block.unlimitedBoost << ' ' << block.realisticBoost
                 << ' ' << static_cast<int>(block.barrier) << ' ' << static_cast<int>(block.movingBarrier)
                 << ' ' << block.playMode;
            if (block.target == training::workshopWarmupTarget) file << ' ' << std::quoted(std::string(block.mapId()));
        };
        for (int i = 7; i < training::warmupTargetCount; ++i)
            writeExtra(settings.warmupBlocks[static_cast<std::size_t>(i)]);
        for (int i = 7; i < training::warmupTargetCount; ++i)
            writeExtra(settings.warmupPresetBlocks[static_cast<std::size_t>(i)]);
        for (const auto& routine : settings.warmupRoutines)
            for (int i = 7; i < training::warmupTargetCount; ++i)
                writeExtra(routine.blocks[static_cast<std::size_t>(i)]);
        file << ' ' << std::quoted(settings.workshopMap) << ' ' << settings.workshopSort << ' ' << settings.workshopFavorites.size();
        for (const auto& id : settings.workshopFavorites) file << ' ' << std::quoted(id);
        training::aim::write(file, settings.aim);
        file << ' ' << settings.markKey << ' ' << settings.markButton;
        const auto writePlaces = [&file](const auto& blocks) {
            for (const auto& block : blocks) file << ' ' << block.position;
        };
        writePlaces(settings.warmupBlocks);
        writePlaces(settings.warmupPresetBlocks);
        for (const auto& routine : settings.warmupRoutines) writePlaces(routine.blocks);
        file << ' ' << settings.minShotSpeed;
        file << '\n';
    });
    savedSettings_ = settings;
    settingsSaveFailed_ = false;
}
