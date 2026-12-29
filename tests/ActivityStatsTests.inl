// Stats for Defense, Freeplay, H-O-R-S-E and the Lab. Included inside TrainingTests.cpp's main routine.
{
    namespace act = training::activity;
    using act::Kind;
    constexpr std::int64_t day = 86400, now = 20000 * day + 3600;
    std::vector<act::Entry> log;
    act::add(log, now, Kind::defense, "shot", 1, 1, 1);
    act::add(log, now + 60, Kind::defense, "shot", 1, 0, 1);
    act::add(log, now, Kind::defense, "shot", 2, 0, 1);
    act::add(log, now - 2 * day, Kind::defense, "shot", 1, 1, 1);
    act::add(log, now, Kind::defense, act::any, 0, 0, 0, 12.4);
    check(log.size() == 4 && log[0].day == 19998 && log[1].made == 1 && log[1].tried == 2, "A day keeps one line per attack and difficulty, oldest first.");

    std::stringstream file;
    act::write(file, log);
    auto loaded = act::read(file);
    log[3].seconds = 12.; // Saved in whole seconds.
    check(!loaded.damaged && !loaded.readOnly && loaded.entries == log, "Results by mode survive a save and a load.");
    std::istringstream none(""), newer("AscendActivity 2\nsomething new\n"), foreign("hello\n"),
        broken("AscendActivity 1\n20000 lab musty 0 3 5 0\n20000 lab musty 0 9 5 0\n20000 golf musty 0 1 5 0\n19999 lab mu");
    check(act::read(none).entries.empty() && !act::read(none).damaged && act::read(newer).readOnly && act::read(foreign).damaged,
          "A first start, a newer file and a foreign file are told apart.");
    loaded = act::read(broken);
    check(loaded.damaged && loaded.entries.size() == 1 && loaded.entries[0].made == 3, "Lines that cannot be right are dropped and the rest is kept.");

    // Two periods of seven days, with attempts on their outermost days.
    std::vector<act::Entry> days;
    act::add(days, now, Kind::lab, "musty", 0, 9, 20, 300.);
    act::add(days, now - 6 * day, Kind::lab, "stall", 0, 6, 20);
    act::add(days, now - 7 * day, Kind::lab, "musty", 0, 5, 20);
    act::add(days, now - 13 * day, Kind::lab, "musty", 0, 5, 20);
    act::add(days, now - 14 * day, Kind::lab, "musty", 0, 20, 20);
    act::add(days, now, Kind::lab, "zap", 0, 0, 2);
    act::add(days, now, Kind::horse, act::game, 0, 1, 1);
    act::add(days, now, Kind::horse, "musty", 0, 2, 3);
    auto report = act::report(days, Kind::lab, 7, now);
    check(report.now.made == 15 && report.now.tried == 42 && report.now.days == 2 && report.now.seconds == 300. && report.before.tried == 40,
          "Seven days hold today and six before it, and the period before holds the seven before that.");
    check(report.trend.size() == 7 && report.trend.front().totals.tried == 20 && report.trend.back().totals.tried == 22, "Each day lands in its own trend step.");
    check(act::change(report) && std::abs(*act::change(report) - (1500.f / 42.f - 25.f)) < .01f, "Success is compared with the period before.");
    check(report.setups.size() == 3 && report.setups[0].what == "stall" && report.setups[1].what == "musty" && report.setups[2].what == "zap",
          "The lowest success rate leads, and too few tries come last.");
    for (const int span : {30, 90, 0}) {
        report = act::report(days, Kind::lab, span, now);
        int tried = 0;
        bool joined = true;
        for (std::size_t i = 0; i < report.trend.size(); ++i) {
            tried += report.trend[i].totals.tried;
            joined &= report.trend[i].start < report.trend[i].end && (!i || report.trend[i].start == report.trend[i - 1].end);
        }
        check(tried == 102 && report.now.tried == 102 && joined && report.trend.back().end == 20001 * day, "Every range holds each try once and ends today.");
        check(!act::change(report), "Nothing earlier means no comparison.");
    }
    report = act::report(days, Kind::horse, 7, now);
    check(report.games == 1 && report.wins == 1 && report.now.tried == 3 && report.setups.size() == 1, "A game of H-O-R-S-E is not one of its shots.");
    check(!act::report(days, Kind::freeplay, 7, now).ever && act::report(days, Kind::lab, 7, now + 60 * day).ever, "An empty mode differs from an empty week.");

    StatsSession run;
    run.run = {now, 0, 1, 1, 2, 6, 10, 3, 5, 4, 0, -1.f, -1};
    run.seconds = 90;
    std::ostringstream csv;
    act::writeCsv(csv, {run}, {{20000, Kind::defense, "shot", 2, 3, 4, 0.}, {20000, Kind::freeplay, act::any, 0, 7, 0, 61.}});
    check(csv.str() == "Date (UTC),Area,Setup,Difficulty,Mode,Made,Attempts,First try made,First try shots,Best streak,Seconds\n"
                       "2024-10-04,Striker,,Intermediate,Timed,6,10,3,5,4,90\n2024-10-04,Defense,shot,Advanced,,3,4,,,,\n2024-10-04,Freeplay,,,,7,,,,,61\n",
          "The spreadsheet has a line per run and per day, with the same number of columns.");
}
