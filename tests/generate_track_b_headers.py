"""Generate C++ headers from Track B research outputs."""
import csv
import json
from pathlib import Path
import sys

PROJECT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PROJECT / "tools" / "replays"))
import sample_data
CSV_PATH = PROJECT / "research" / "VARIATION_SCREENING.csv"
JSON_PATH = PROJECT / "research" / "defense_15_tracks.json"
OUT_SCREENING = PROJECT / "src" / "ShotScreeningData.h"
OUT_DEFENSE = PROJECT / "src" / "DefenseRecordedTracks.h"

EXERCISE_MAP = {"Striker": 0, "Double Taps": 1, "Aerial Shots": 2}
TIER_MAP = {"Beginner": 0, "Intermediate": 1, "Advanced": 2}
SITUATION_TITLES = {
    "ground_carry_flick": "Ground Carry / Flick",
    "air_dribble": "Air Dribble",
    "direct_shot": "Direct Shot",
    "corner_wall_clear": "Corner / Wall Clear",
    "backboard_rebound": "Backboard Rebound / Slot Clear",
}


def emit_screening():
    buckets = {}
    with CSV_PATH.open(newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            ex = EXERCISE_MAP[row["exercise"]]
            tier = TIER_MAP[row["tier"]]
            slot = int(row["slot"]) - 1
            buckets.setdefault((ex, tier), {})[slot] = row

    lines = [
        "#pragma once",
        "#include <array>",
        "#include <cstddef>",
        "#include <optional>",
        '#include "Training.h"',
        "",
        "namespace training {",
        "",
        "struct ShotScreening {",
        "    bool variationAllowed;",
        "    float speedPct;",
        "    float angleDeg;",
        "    float carOffset;",
        "    float carYawDeg;",
        "    int realisticBoost;",
        "};",
        "",
    ]
    all_rows = []
    offsets = {}
    for ex in range(3):
        for tier in range(3):
            slots = buckets.get((ex, tier), {})
            start = len(all_rows)
            for idx in range(len(slots)):
                r = slots[idx]
                all_rows.append(
                    f"    {{{1 if int(r['variation_allowed']) else 0}, "
                    f"{float(r['speed_pct']):.2f}f, {float(r['angle_deg']):.2f}f, "
                    f"{float(r['car_offset']):.2f}f, {float(r['car_yaw_deg']):.2f}f, "
                    f"{int(round(float(r['realistic_boost'])))}}},"
                )
            offsets[(ex, tier)] = (start, len(slots))

    lines.append(f"inline constexpr std::array<ShotScreening, {len(all_rows)}> shotScreeningRows{{{{")
    lines.extend(all_rows)
    lines.append("}};")
    lines.append("")
    lines.append("inline constexpr std::pair<std::size_t, std::size_t> shotScreeningRanges[3][3] = {")
    for ex in range(3):
        pairs = ", ".join(f"{{{offsets[(ex, t)][0]}, {offsets[(ex, t)][1]}}}" for t in range(3))
        lines.append(f"    {{{pairs}}},")
    lines.append("};")
    lines.append("")
    lines.append("inline std::optional<ShotScreening> findShotScreening(Exercise ex, int tier, std::size_t slot)")
    lines.append("{")
    lines.append("    const int ei = static_cast<int>(ex);")
    lines.append("    if (ei < 0 || ei >= 3 || tier < 0 || tier >= 3) return std::nullopt;")
    lines.append("    const auto [start, count] = shotScreeningRanges[ei][tier];")
    lines.append("    if (slot >= count) return std::nullopt;")
    lines.append("    return shotScreeningRows[start + slot];")
    lines.append("}")
    lines.append("")
    lines.append("} // namespace training")
    OUT_SCREENING.write_text("\n".join(lines) + "\n", encoding="utf-8")


def fmt_sample(s):
    px, py, pz = s["pos"]
    vx, vy, vz = s["vel"]
    qx, qy, qz, qw = s["quat"]  # JSON is xyzw -> QuatSample is {w, x, y, z}
    ax, ay, az = s["angVel"]
    boosting = "true" if s["boosting"] else "false"
    return (
        f"    {{{s['time']:.6f}f, {{{px:.4f}f, {py:.4f}f, {pz:.4f}f}}, "
        f"{{{vx:.4f}f, {vy:.4f}f, {vz:.4f}f}}, {{{ax:.4f}f, {ay:.4f}f, {az:.4f}f}}, "
        f"{{{qw:.8f}f, {qx:.8f}f, {qy:.8f}f, {qz:.8f}f}}, {boosting}}},"
    )


def pack_sample(s):
    qx, qy, qz, qw = s["quat"]
    return sample_data.pack([f"{s['time']:.6f}", *(f"{n:.4f}" for k in ("pos", "vel", "angVel") for n in s[k]),
                             *(f"{n:.8f}" for n in (qw, qx, qy, qz))], s["boosting"])


def emit_defense():
    data = json.loads(JSON_PATH.read_text(encoding="utf-8"))
    scenarios = data["scenarios"]
    lines = [
        "#pragma once",
        "#include <array>",
        "#include <cstddef>",
        "#include <initializer_list>",
        "#include <span>",
        '#include "Training.h"',
        "",
        "namespace defense::recorded {",
        "",
        "struct Sample {",
        "    float time;",
        "    training::Position pos, vel, angVel;",
        "    training::QuatSample quat;",
        "    bool boosting;",
        "};",
        "",
        "// Sample arrays are filled before main from the binary files in data/, which are built into the program",
        "// (data/AscendData.rc), so their rows stay out of the source.",
        "enum class SampleData { tracks = 101, takes = 102, specials = 103 };",
        "// Fills the arrays, in order. False, leaving them zero, if the program has no such file or its size differs.",
        "bool loadSamples(SampleData data, std::initializer_list<std::span<Sample>> arrays);",
        "// Zero-filled room for the rows. A plain Sample array starts with every quat at identity, which stores the",
        "// whole array in the program file.",
        "template <std::size_t N> union SampleRows { char empty{}; Sample rows[N]; };",
        "#define ASCEND_SAMPLE_ROWS(name, count) \\",
        "    inline SampleRows<count> name##Storage; \\",
        "    inline constexpr auto& name = name##Storage.rows",
        "",
        "struct Scenario {",
        "    const char* id;",
        "    const char* title;",
        "    int tier;",
        "    const char* situation;",
        "    const char* replayId;",
        "    float duration;",
        "    float eventTime;",
        "    float initiationTime;",
        "    bool slotRead;",
        "    Sample defenderStart;",
        "    int defenderBoost;",
        "    const Sample* attacker;",
        "    std::size_t attackerCount;",
        "    const Sample* ball;",
        "    std::size_t ballCount;",
        "};",
        "",
        "inline constexpr std::array<const char*, 3> tierLabels{\"Beginner\", \"Intermediate\", \"Advanced\"};",
        "inline constexpr std::array<const char*, 3> rankRanges{\"Bronze - Platinum\", \"Diamond - Champion\", \"GC - SSL\"};",
        "inline constexpr int scenariosPerTier = 5;",
        "",
    ]

    entries, arrays = [], []
    for idx, sc in enumerate(scenarios):
        tier = TIER_MAP[sc["tier"]]
        title = SITUATION_TITLES[sc["situation"]]
        att_name = f"kAttacker{idx}"
        ball_name = f"kBall{idx}"
        arrays += [(att_name, [pack_sample(s) for s in sc["attacker"]]), (ball_name, [pack_sample(s) for s in sc["ball"]])]
        d = sc["defender_start"]
        d_boost = max(25, min(100, int(round(float(d.get("boost", 50.0))))))
        d_lit = fmt_sample(d).strip().rstrip(",")
        entries.append(
            f"    {{\"{sc['id']}\", \"{title}\", {tier}, \"{sc['situation']}\", "
            f"\"{sc['source']['replay_id']}\", {sc['duration']:.6f}f, {sc['event_time']:.6f}f, "
            f"{sc['initiation_time']:.6f}f, {'true' if sc['objective'] == 'clear_slot_rebound' else 'false'}, "
            f"{d_lit}, {d_boost}, {att_name}, std::size({att_name}), {ball_name}, std::size({ball_name})}},"
        )

    lines += sample_data.write(OUT_DEFENSE.parent, "tracks", arrays)
    lines.append("")
    lines.append(f"inline constexpr std::array<Scenario, {len(entries)}> scenarios{{{{")
    lines.extend(entries)
    lines.append("}};")
    lines.append("")
    lines.append("inline const Scenario& scenarioAt(int tier, std::size_t slot)")
    lines.append("{")
    lines.append("    const int t = tier < 0 ? 0 : tier > 2 ? 2 : tier;")
    lines.append("    return scenarios.at(static_cast<std::size_t>(t * scenariosPerTier) + (slot % scenariosPerTier));")
    lines.append("}")
    lines.append("")
    lines.append("} // namespace defense::recorded")
    OUT_DEFENSE.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    emit_screening()
    emit_defense()
    print(f"Generated {OUT_SCREENING.name} and {OUT_DEFENSE.name}")
