"""Pick Defense's pools of ranked clips and write them for Ascend.

    python select_defense_takes.py <mesh folder> <clip folder of mine_defense_takes.py> [takes per shot]

Every shot keeps its first recording and gains clips from its own tier and situation. They are chosen to
start alike, so the opening gives little away, and to finish as differently as possible. No replay is used
twice in a pool, no possession twice at all. Writes research/defense_takes.json and src/DefenseTakes.h.
"""
import json
import math
from pathlib import Path
import sys

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / "tests"))
import RocketSim as rs
import sample_data
import verify_defense_tracks as v


def samples(rows, mirror=False, shift=(0, 0)):
    moved = []
    for row in rows:
        s = v.orient(v.parsed_sample(row), mirror=mirror)
        moved.append(v.replace(s, pos=(s.pos[0] + shift[0], s.pos[1] + shift[1], s.pos[2])))
    return moved


def flight(sample, arena):
    """Where and when the struck ball crosses the line, or drops into the slot."""
    arena.reset_kickoff(0)
    arena.ball.set_state(v.sim_state(rs.BallState(), sample))
    for tick in range(1, 601):
        arena.step(1)
        b = arena.ball.get_state()
        if b.pos.y < -5120:
            return tick / 120, b.pos.x, b.pos.z
    slot = v.slot_time(sample, arena)
    return (slot, 0, 300) if slot is not None else None


def describe(clip, arena, side):
    """Opening and finish, both seen from the same side of the field."""
    mirror = clip["ball"][0]["pos"][0] * side < 0
    ball, car = samples(clip["ball"], mirror), samples(clip["attacker"], mirror)
    end = flight(ball[-1], arena)
    if not end:
        return None
    strike = v.Track(ball).nearest(clip["event_time"])
    seconds, x, z = end
    opening = [*(p / 1400 for p in ball[0].pos[:2]), *(p / 1400 for p in car[0].pos[:2]),
               *(s / 1200 for s in ball[0].vel[:2])]
    finish = [x / 450, z / 280, (clip["duration"] + seconds) / .5, clip["event_time"] / .5,
              strike.pos[0] / 700, strike.pos[1] / 700, strike.pos[2] / 350, math.hypot(*ball[-1].vel) / 700]
    return opening, finish


def room(clip, arena):
    """How far the whole play can slide and still score, without leaving a wall it uses."""
    slot = clip["objective"] == "clear_slot_rebound"

    def works(shift):
        for row in clip["ball"] + clip["attacker"]:
            x, y = row["pos"][0] + shift[0], row["pos"][1] + shift[1]
            if ((shift[0] and 4096 - abs(x) < 420) or (shift[1] and 5120 - abs(y) < 420)
                    or (8064 - abs(x) - abs(y)) * .7071 < 420):
                return False
        # The player's own start does not move, so the attack must not land on top of it.
        for row, minimum in ((clip["ball"][0], 1800), (clip["attacker"][0], 440)):
            if math.dist((row["pos"][0] + shift[0], row["pos"][1] + shift[1]), clip["defender_start"]["pos"][:2]) < minimum:
                return False
        for mirror in (False, True):
            last = samples(clip["ball"][-1:], mirror, (-shift[0] if mirror else shift[0], shift[1]))[0]
            if (v.slot_time(last, arena) is None) if slot else not v.reaches_goal(last, arena):
                return False
        return True

    def widest(axis):
        for size in range(200, 39, -20):
            if all(works((size * p, 0) if axis == 0 else (0, size * p)) for p in (-1, -.75, -.5, -.25, .25, .5, .75, 1)):
                return size
        return 0
    x, y = widest(0), widest(1)
    while x and y and not all(works((x * a, y * b)) for a in (-1, -.5, .5, 1) for b in (-1, -.5, .5, 1)):
        x, y = (0 if s * .75 < 30 else s * .75 for s in (x, y))
    # Checked on a grid. The margin covers the spots in between, which Ascend picks at random.
    return [round(x * .8), round(y * .8)]


def overlaps(a, b):
    a, d, b, e = a["source"], a["duration"], b["source"], b["duration"]
    return (a["replay_id"] == b["replay_id"] and max(a["start_s"], b["start_s"]) < min(a["start_s"] + d, b["start_s"] + e))


def choose(anchor, clips, used, arena, wanted):
    side = 1 if anchor["ball"][0]["pos"][0] >= 0 else -1
    first = describe(anchor, arena, side)
    options = []
    for clip in clips:
        if clip["duration"] > 8.5 or any(overlaps(clip, other) for other in used + [anchor]):
            continue
        seen = describe(clip, arena, side)
        if seen:
            options.append((math.dist(first[0], seen[0]), seen[1], clip))
    # The closest openings, as long as that leaves a real choice of finishes.
    options.sort(key=lambda o: o[0])
    options = options[:max(wanted * 4, len(options) // 2)]
    pool, finishes = [], [first[1]]
    while options and len(pool) < wanted:
        best = max(options, key=lambda o: min(math.dist(o[1], f) for f in finishes) - .35 * o[0])
        if min(math.dist(best[1], f) for f in finishes) < 1:
            options.remove(best)
            continue
        pool.append(dict(best[2], opening_distance=round(best[0], 2)))
        finishes.append(best[1])
        options = [o for o in options if o is not best and o[2]["source"]["replay_id"] != best[2]["source"]["replay_id"]]
    return pool


def emit(path, anchors, rooms, takes):
    def number(x):
        return f"{x:.4f}f"

    def triple(p):
        return "{" + ", ".join(number(x) for x in p) + "}"

    def sample(s):
        x, y, z, w = s["quat"]
        return (f"{{{s['time']:.6f}f, {triple(s['pos'])}, {triple(s['vel'])}, {triple(s['angVel'])}, "
                f"{{{w:.7f}f, {x:.7f}f, {y:.7f}f, {z:.7f}f}}, {'true' if s['boosting'] else 'false'}}}")

    def packed(s):
        x, y, z, w = s["quat"]
        return sample_data.pack([f"{s['time']:.6f}", *(f"{n:.4f}" for k in ("pos", "vel", "angVel") for n in s[k]),
                                 *(f"{n:.7f}" for n in (w, x, y, z))], s["boosting"])
    lines = ["#pragma once", "", "// Generated by tools/replays/select_defense_takes.py from ranked replays. Do not edit by hand.",
             "// Sources are in research/defense_takes.json.", "", '#include "DefensePlay.h"', "", "namespace defense::recorded {", ""]
    arrays = [(f"kTake{name}{n}", [packed(s) for s in take[key]])
              for n, take in enumerate(takes) for name, key in (("Car", "attacker"), ("Ball", "ball"))]
    lines += sample_data.write(path.parent, "takes", arrays)
    lines += ["", f"inline constexpr std::array<PlayRoom, {len(rooms)}> scenarioRoom{{{{"]
    lines += [f"    {{{number(x)}, {number(y)}}}," for x, y in rooms]
    lines += ["}};", "", f"inline constexpr std::array<Take, {len(takes)}> takes{{{{"]
    titles = {"ground_carry_flick": "Ground Carry / Flick", "air_dribble": "Air Dribble", "direct_shot": "Direct Shot",
              "corner_wall_clear": "Corner / Wall Clear", "backboard_rebound": "Backboard Rebound / Slot Clear"}
    for n, t in enumerate(takes):
        lines.append(f"    {{{t['scenario']}, {{{number(t['room'][0])}, {number(t['room'][1])}}}, "
                     f"{{\"{t['id']}\", \"{titles[t['situation']]}\", {v.TIERS.index(t['tier'])}, \"{t['situation']}\", "
                     f"\"{t['source']['replay_id']}\", {t['duration']:.6f}f, {t['event_time']:.6f}f, "
                     f"{t['initiation_time']:.6f}f, {'true' if t['objective'] == 'clear_slot_rebound' else 'false'}, {sample(t['defender_start'])}, "
                     f"{round(t['defender_start']['boost'])}, kTakeCar{n}, std::size(kTakeCar{n}), kTakeBall{n}, std::size(kTakeBall{n})}}}},")
    lines += ["}};", "", """// Take 0 is the shot's first recording, the rest are its pool.
inline int takeCount(int scenario)
{
    return 1 + static_cast<int>(std::ranges::count(takes, scenario, &Take::scenario));
}

inline const Take* extraTake(int scenario, int take)
{
    for (const auto& t : takes) if (t.scenario == scenario && --take == 0) return &t;
    return nullptr;
}

inline const Scenario& takeAt(int scenario, int take)
{
    const auto* extra = extraTake(scenario, take);
    return extra ? extra->clip : scenarios.at(static_cast<std::size_t>(scenario));
}

inline const Scenario& openingClip(const Opening& entry)
{
    return entry.special ? *entry.special : takeAt(entry.scenario, entry.take);
}

inline PlayRoom roomAt(int scenario, int take)
{
    const auto* extra = extraTake(scenario, take);
    return extra ? extra->room : scenarioRoom.at(static_cast<std::size_t>(scenario));
}

template <class Random> Play choosePlay(int scenario, int take, bool moves, Random& rng)
{
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    const auto room = moves ? roomAt(scenario, take) : PlayRoom{};
    const float x = unit(rng) * room.x, y = unit(rng) * room.y;
    return buildPlay(takeAt(scenario, take), take, {x, y, 0.f});
}

template <class Random> void selectPlayIfNeeded(Play& play, int scenario, bool varies, Random& rng)
{
    if (play.clip) return;
    const int take = varies ? std::uniform_int_distribution<int>(0, takeCount(scenario) - 1)(rng) : 0;
    play = choosePlay(scenario, take, varies, rng);
}""", "", "} // namespace defense::recorded", ""]
    path.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def main():
    rs.init(sys.argv[1])
    wanted = int(sys.argv[3]) if len(sys.argv) > 3 else 7
    # Clips a later check turned down, as "replay id:event frame".
    rejects_file = PROJECT / "research/defense_take_rejects.txt"
    rejects = {line.split()[0] for line in rejects_file.read_text().splitlines() if line.strip()} if rejects_file.exists() else set()
    arena = rs.Arena(rs.GameMode.SOCCAR)
    anchors = json.loads((PROJECT / "research/defense_15_tracks.json").read_bytes())["scenarios"]
    clips = [c for f in sorted(Path(sys.argv[2]).glob("*.clips.json")) for c in json.loads(f.read_bytes())["clips"]
             if c["initiation_time"] >= 2.5 and math.dist(c["defender_start"]["pos"][:2], c["ball"][0]["pos"][:2]) >= 1800
             and f"{c['source']['replay_id']}:{c['source']['event_frame']}" not in rejects]
    clips.sort(key=lambda c: (c["source"]["replay_id"], c["source"]["event_frame"]))
    takes, used = [], list(anchors)
    for i, anchor in enumerate(anchors):
        same = [c for c in clips if (c["tier"], c["situation"]) == (anchor["tier"], anchor["situation"])]
        pool = choose(anchor, same, used, arena, wanted)
        for n, clip in enumerate(pool, 2):
            used.append(clip)
            takes.append(dict(clip, id=f"{anchor['id']}-{n}", scenario=i, room=room(clip, arena)))
        print(f"{anchor['id']:34} {len(same):4} clips, {1 + len(pool)} takes, opening distance",
              [c["opening_distance"] for c in pool])
    (PROJECT / "research/defense_takes.json").write_text(
        json.dumps(dict(schema_version=1, quat_order="xyzw", takes=takes)) + "\n", encoding="utf-8")
    emit(PROJECT / "src/DefenseTakes.h", anchors, [room(a, arena) for a in anchors], takes)
    print(len(takes), "takes from", len({t["source"]["replay_id"] for t in takes}), "replays")


if __name__ == "__main__":
    main()
