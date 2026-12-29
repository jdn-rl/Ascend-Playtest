"""Find new Defense attacks in ranked replays, from download to a list to play.

    python pipeline.py run --matches 5 [--playlist ranked-duels] [--ranks gold,diamond]
    python pipeline.py list                      what was found, and why the rest was not used
    python pipeline.py review <data folder>      put the open candidates in Ascend's data folder to be played
    python pipeline.py verdicts <data folder>    read what was kept and rejected in the game
    python pipeline.py keep|reject <id> [why]    the same by hand
    python pipeline.py publish                   add the kept attacks to Defense

`run` can be stopped and started again. Replays, reports and decisions stay in the work folder (--work), outside the
repository. Only `publish` changes source files. Needs the Python with RocketSim, and the defense_reach program from a
normal build. The Ballchasing token is read by fetch_ranked_replays.py and only sent there.
"""
import argparse
import csv
import json
import math
from collections import Counter
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[1]
sys.path[:0] = [str(HERE), str(PROJECT / "tests")]
SLOTS = {"ground_carry_flick": 0, "air_dribble": 1, "direct_shot": 2, "corner_wall_clear": 3, "backboard_rebound": 4}
TIERS = ("Beginner", "Intermediate", "Advanced")
SAME_OPENING, SAME_FINISH = .5, 1.  # Distances of select_defense_takes.describe() that a player would not tell apart.


def build_folder():
    """The workspace's build folder, which holds the arena meshes. From the main checkout or a worktree inside it."""
    folders = [f for parent in PROJECT.parents for f in (parent, parent / "build")]
    return next((f for f in folders if (f / "rsmeshes").is_dir()), PROJECT.parent / "build")


def first(paths):
    return next((p for p in paths if p.exists()), None)


def load(path, empty):
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else empty


def save(path, data):
    part = path.with_suffix(".part")
    part.write_text(json.dumps(data, indent=1), encoding="utf-8")
    part.replace(path)


def name_of(clip):
    return f"{clip['situation'].replace('_', '-')}-{clip['source']['replay_id'][:8]}-{clip['source']['event_frame']}"


def numbers(sample):
    x, y, z, w = sample["quat"]
    values = [f"{sample['time']:.6f}", *(f"{n:.4f}" for k in ("pos", "vel", "angVel") for n in sample[k]),
              *(f"{n:.7f}" for n in (w, x, y, z)), str(int(bool(sample["boosting"])))]
    return " ".join(values)


def write_candidates(path, clips):
    """The file src/DefenseCandidates.h reads."""
    lines = ["ascend-candidates 1"]
    for clip in clips:
        lines.append(" ".join(map(str, (
            "clip", name_of(clip), clip["situation"], TIERS.index(clip["tier"]), clip["source"]["replay_id"],
            f"{clip['duration']:.6f}", f"{clip['event_time']:.6f}", f"{clip['initiation_time']:.6f}",
            int(clip["objective"] == "clear_slot_rebound"), round(clip["defender_start"]["boost"]),
            len(clip["attacker"]), len(clip["ball"])))))
        lines += [numbers(clip["defender_start"]), *map(numbers, clip["attacker"]), *map(numbers, clip["ball"])]
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def shipped():
    anchors = json.loads((PROJECT / "research/defense_15_tracks.json").read_bytes())["scenarios"]
    takes = json.loads((PROJECT / "research/defense_takes.json").read_bytes())["takes"]
    return anchors, takes


def screen(args):
    """Sort every mined clip into candidates and rejects."""
    import RocketSim as rs
    import defense_rotation as rotation
    import select_defense_takes as pick
    rs.init(str(args.meshes))
    arena = rs.Arena(rs.GameMode.SOCCAR)
    anchors, takes = shipped()
    turned_down = {line.split()[0] for line in (PROJECT / "research/defense_take_rejects.txt").read_text().splitlines() if line.strip()}
    specials = json.loads((PROJECT / "research/defense_specials.json").read_bytes())
    results = [load(f, {}) for f in sorted((args.work / "clips").glob("*.clips.json"))]
    clips = [c for r in results for c in r["clips"]]
    clips.sort(key=lambda c: (c["source"]["replay_id"], c["source"]["event_frame"]))
    rejects = [dict(r, replay=result["replay"]) for result in results for r in result.get("rejects", [])]
    accepted = []

    def turn_down(clip, reason):
        source = clip["source"]
        rejects.append(dict(replay=source["replay_id"], situation=clip["situation"], tier=clip["tier"], event_s=source["event_s"],
                            event_frame=source["event_frame"], reason=reason))

    started = []
    for clip in clips:
        if clip["initiation_time"] < 2.5:
            turn_down(clip, "starts too close to the takeoff")
        elif math.dist(clip["defender_start"]["pos"][:2], clip["ball"][0]["pos"][:2]) < 1800:
            turn_down(clip, "player starts on top of the ball")
        elif clip["duration"] > 8.5:
            turn_down(clip, "takes too long")
        elif not rotation.room(clip):
            turn_down(clip, "the attack starts on top of the player")
        elif (f"{clip['source']['replay_id']}:{clip['source']['event_frame']}" in turned_down
              or (clip["source"]["replay_id"][:8], int(clip["event_time"] * 1000)) in rotation.FLAGGED):
            turn_down(clip, "flagged or turned down before")
        else:
            started.append(clip)

    # Can the player get there before there is an attack? The plugin's own rule decides, and so does its repair.
    listed = args.work / "reach.txt"
    write_candidates(listed, started)
    done = subprocess.run([str(args.reach), str(listed)], capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"defense_reach failed: {done.stderr.strip() or done.returncode}")
    reach = {line.split(maxsplit=1)[0]: line.split(maxsplit=1)[1] for line in done.stdout.splitlines() if line}

    known = [(c, c["id"], pick.describe(c, arena, 1)) for c in anchors + takes]
    for clip in started:
        fair = reach.get(name_of(clip), "missing")
        if fair in ("unfair", "missing"):
            turn_down(clip, "the player reaches the ball before there is an attack")
            continue
        twin = next((n for other, n, _ in known if pick.overlaps(clip, other)), None)
        source = clip["source"]
        twin = twin or next((s["id"] for s in specials if s["replay"] == source["replay_id"]
                             and s["start_frame"] <= source["event_frame"] <= s["goal_frame"]), None)
        if twin:
            turn_down(clip, f"same possession as {twin}")
            continue
        seen = pick.describe(clip, arena, 1)
        if not seen:
            turn_down(clip, "does not score")
            continue
        twin = next((n for other, n, looks in known if looks and (other["tier"], other["situation"]) == (clip["tier"], clip["situation"])
                     and math.dist(looks[0], seen[0]) < SAME_OPENING and math.dist(looks[1], seen[1]) < SAME_FINISH), None)
        if twin:
            turn_down(clip, f"plays like {twin}")
            continue
        known.append((clip, name_of(clip), seen))
        accepted.append(dict(clip, id=name_of(clip), reach=fair))
    save(args.work / "candidates.json", accepted)
    save(args.work / "rejects.json", rejects)


def report(args):
    clips, rejects = load(args.work / "candidates.json", []), load(args.work / "rejects.json", [])
    decisions = load(args.work / "decisions.json", {})
    with (args.work / "candidates.csv").open("w", newline="", encoding="utf-8") as out:
        rows = csv.writer(out)
        rows.writerow(("Id", "Difficulty", "Attack", "Ranks", "Replay", "At (s)", "Length (s)", "Start", "Verdict", "Why"))
        for c in clips:
            verdict = decisions.get(c["id"], {})
            rows.writerow((c["id"], c["tier"], c["situation"], " / ".join(c["source"]["lobby_ranks"]),
                           "https://ballchasing.com/replay/" + c["source"]["replay_id"], c["source"]["start_s"], round(c["duration"], 2),
                           c["reach"], verdict.get("verdict", ""), verdict.get("why", "")))
    with (args.work / "rejects.csv").open("w", newline="", encoding="utf-8") as out:
        rows = csv.writer(out)
        rows.writerow(("Replay", "At (s)", "Difficulty", "Attack", "Reason"))
        for r in rejects:
            rows.writerow(("https://ballchasing.com/replay/" + r["replay"], r["event_s"], r["tier"], r["situation"], r["reason"]))
    replays = [load(f, {}) for f in (args.work / "clips").glob("*.clips.json")]
    print(f"{len(replays)} replays, {sum(r['tier'] is None for r in replays)} left out because the lobby spans two difficulties")
    print(f"\n{len(clips)} candidates")
    found = Counter((c["tier"], c["situation"]) for c in clips)
    for tier in TIERS:
        for kind in SLOTS:
            if found[tier, kind]:
                print(f"  {tier:13} {kind:20} {found[tier, kind]}")
    verdicts = Counter(decisions.get(c["id"], {}).get("verdict", "not played yet") for c in clips)
    print("  " + ", ".join(f"{n} {k}" for k, n in verdicts.items()))
    print(f"\n{len(rejects)} rejected")
    grouped = Counter(r["reason"].split(" as ")[0] if r["reason"].startswith("same") else
                      "plays like one already there" if r["reason"].startswith("plays like") else r["reason"] for r in rejects)
    for reason, n in grouped.most_common():
        print(f"  {n:5} {reason}")
    print(f"\nLists: {args.work / 'candidates.csv'}\n       {args.work / 'rejects.csv'}")


def run(args):
    args.work.mkdir(parents=True, exist_ok=True)
    replays = args.work / "replays"
    if not args.offline:
        from fetch_ranked_replays import RANKS, fetch
        ranks = tuple(args.ranks.split(",")) if args.ranks else RANKS
        if unknown := set(ranks) - set(RANKS):
            sys.exit(f"Unknown rank: {', '.join(unknown)}. Use {', '.join(RANKS)}")
        fetch(args.playlist, replays, args.decoder, args.matches, ranks, args.known)
    subprocess.run([sys.executable, str(HERE / "mine_defense_takes.py"), str(args.meshes), str(args.work / "clips"), str(replays)], check=True)
    screen(args)
    report(args)


def decide(args, name, verdict, why=""):
    if name not in {c["id"] for c in load(args.work / "candidates.json", [])}:
        print(f"Not a candidate: {name}")
        return
    decisions = load(args.work / "decisions.json", {})
    decisions[name] = dict(verdict=verdict, why=why)
    save(args.work / "decisions.json", decisions)
    print(f"{verdict}: {name}")


def review(args):
    decisions = load(args.work / "decisions.json", {})
    clips = [c for c in load(args.work / "candidates.json", []) if c["id"] not in decisions]
    if not args.folder.is_dir():
        sys.exit(f"No such folder: {args.folder}")
    write_candidates(args.folder / "AscendDefenseCandidates.txt", clips)
    print(f"{len(clips)} attacks to play. In Ascend: Defense, then New Attacks.")


def verdicts(args):
    file = args.folder / "AscendDefenseVerdicts.txt"
    # A later line replaces an earlier one, so a changed mind counts.
    for line in file.read_text(encoding="utf-8").splitlines() if file.exists() else ():
        name, verdict, *why = line.split(maxsplit=2)
        if verdict in ("keep", "reject"):
            decide(args, name, verdict, *why)


def publish(args):
    """Adds the kept clips after the takes that are there, so nothing already in Defense changes its number."""
    import RocketSim as rs
    import select_defense_takes as pick
    rs.init(str(args.meshes))
    arena = rs.Arena(rs.GameMode.SOCCAR)
    decisions = load(args.work / "decisions.json", {})
    anchors, takes = shipped()
    kept = [c for c in load(args.work / "candidates.json", []) if decisions.get(c["id"], {}).get("verdict") == "keep"
            and not any(pick.overlaps(c, other) for other in anchors + takes)]
    rows = []
    for clip in kept:
        scenario = TIERS.index(clip["tier"]) * len(SLOTS) + SLOTS[clip["situation"]]
        number = 1 + sum(t["scenario"] == scenario for t in takes)
        used = {t["id"] for t in takes}
        label = next(n for n in range(number + 1, 999) if f"{anchors[scenario]['id']}-{n}" not in used)
        take = dict(clip, id=f"{anchors[scenario]['id']}-{label}", scenario=scenario, room=pick.room(clip, arena), opening_distance=None)
        take.pop("reach")
        takes.append(take)
        # Focused only. Live 1v1 needs the bot screen in tests/sim/DefensePools.cpp first.
        rows.append(f'    {{{scenario}, {number}, "{take["id"]}", true, false, nullptr, {TIERS.index(clip["tier"])} }},')
        print(f"{clip['id']} is now {take['id']}")
    if not kept:
        return print("Nothing new to publish.")
    if args.dry_run:
        return
    (PROJECT / "research/defense_takes.json").write_text(json.dumps(dict(schema_version=1, quat_order="xyzw", takes=takes)) + "\n", encoding="utf-8")
    pick.emit(PROJECT / "src/DefenseTakes.h", anchors, [pick.room(a, arena) for a in anchors], takes)
    header = PROJECT / "src/DefenseRotation.h"
    text = header.read_text(encoding="utf-8")
    array = text.index("inline constexpr Opening rotation[]{")
    end = text.index("\n};", array)
    text = text[:end] + "\n" + "\n".join(rows) + text[end:]
    header.write_text(text, encoding="utf-8", newline="\n")
    print("Build, run the tests, then tests/sim/DefensePools.cpp.")


def main():
    build = build_folder()
    shared = argparse.ArgumentParser(add_help=False)
    shared.add_argument("--work", type=Path, default=build / "defense-pipeline")
    shared.add_argument("--meshes", type=Path, default=build / "rsmeshes")
    shared.add_argument("--reach", type=Path, default=first([build / "planned/ninja/defense_reach.exe", *build.glob("*/defense_reach.exe"), *build.glob("*/*/defense_reach.exe")]))
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    go = commands.add_parser("run", parents=[shared])
    go.add_argument("--playlist", choices=("ranked-duels", "ranked-doubles"), default="ranked-duels")
    go.add_argument("--ranks", help="comma separated, all by default")
    go.add_argument("--matches", type=int, default=5, help="for each rank")
    go.add_argument("--decoder", type=Path, default=first(build.glob("ascend-replay-tools/*/rrrocket.exe")))
    go.add_argument("--known", type=Path, nargs="*", default=[p for p in (build / "defense-replays",) if p.is_dir()], help="folders with replays not to fetch again")
    go.add_argument("--offline", action="store_true", help="only use replays already in the work folder")
    commands.add_parser("list", parents=[shared])
    for name in ("review", "verdicts"):
        commands.add_parser(name, parents=[shared]).add_argument("folder", type=Path)
    for name in ("keep", "reject"):
        one = commands.add_parser(name, parents=[shared])
        one.add_argument("id")
        one.add_argument("why", nargs="*")
    commands.add_parser("publish", parents=[shared]).add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    if args.command == "run" and not args.reach:
        sys.exit("Build Ascend first: defense_reach.exe was not found.")
    if args.command in ("keep", "reject"):
        decide(args, args.id, args.command, " ".join(args.why))
    else:
        dict(run=run, list=report, review=review, verdicts=verdicts, publish=publish)[args.command](args)


if __name__ == "__main__":
    main()
