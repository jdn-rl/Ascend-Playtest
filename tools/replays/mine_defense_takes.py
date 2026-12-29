"""Find every ranked clip that could stand in for one of Defense's recorded attacks.

    python mine_defense_takes.py <mesh folder> <out folder> <replay folder> [<replay folder> ...]

Uses the classification, continuity, scoring and save checks of tests/verify_defense_tracks.py, but keeps
all clips that pass on both sides instead of the best one. One result file per replay, so a second run only
looks at new replays. select_defense_takes.py picks the pools from the results.
"""
from collections import Counter
from concurrent.futures import ProcessPoolExecutor, as_completed
from dataclasses import replace
import json
import math
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests"))

LEADS = (2.65, 3, 3.5, 4, 4.5, 5, 6)
work = {}


def prepare(meshes):
    import RocketSim as rs
    import verify_defense_tracks as v
    rs.init(meshes)
    work.update(v=v, arena=rs.Arena(rs.GameMode.SOCCAR), cars=rs.Arena(rs.GameMode.SOCCAR), saves=rs.Arena(rs.GameMode.SOCCAR))
    work.update(car=work["cars"].add_car(rs.Team.ORANGE), player=work["saves"].add_car(rs.Team.BLUE))


def tier_of(meta):
    """The whole lobby has to be in the tier, as for the first 15 clips."""
    ranks = [p.get("rank") for side in ("blue", "orange") for p in meta[side]["players"]]
    if not ranks or not all(ranks):
        return None, []
    groups = {0 if r["tier"] <= 9 else 1 if r["tier"] <= 15 else 2 for r in ranks}
    return (groups.pop() if len(groups) == 1 else None), [r["name"].split(" Division")[0] for r in ranks]


def clip_of(kind, event, attacker, ball, cars, slot_read, counts):
    v, arena = work["v"], work["arena"]
    begin = v.initiation(attacker, event)
    if not begin:
        counts["no takeoff"] += 1
        return None
    turn = attacker.team == 0
    last, board = event.time + .075, None
    if kind == "backboard_rebound":
        history = ball.between(event.time, event.time + 2.8)
        board = next((b for a, b in zip(history, history[1:])
                      if v.orient(a, turn).vel[1] < -100 and v.orient(b, turn).vel[1] > 90
                      and v.orient(b, turn).pos[1] < -4830 and b.pos[2] > 600), None)
        if not board:
            counts["no board"] += 1
            return None
        last = board.time + .08
    ends = [last]
    if not slot_read and kind in ("corner_wall_clear", "backboard_rebound", "air_dribble"):
        ends.extend(s.time + .065 for s in ball.between(last + .1, last + 3.2)
                    if math.dist(s.pos, attacker.nearest(s.time).pos) < 195)
    for end in ends:
        raw = ball.between(last - .14, end)
        if not raw:
            continue
        terminal = v.orient(raw[-1], turn)
        if v.slot_time(terminal, arena) is None if slot_read else not v.reaches_goal(terminal, arena):
            counts["does not score"] += 1
            continue
        clip = next((c for lead in LEADS if (c := v.scene(ball, attacker, begin, end, lead))), None)
        if not clip:
            counts["no clean lead-in"] += 1
            continue
        start, attack, track = clip
        if any(math.dist(c.nearest(s.time).pos, s.pos) < 215 for s in ball.between(start, end) for c in cars
               if c is not attacker and c.times[0] <= s.time <= c.times[-1]):
            counts["another car involved"] += 1
            continue
        track = [replace(v.parsed_sample(s.output(start)), frame=s.frame) for s in track]
        attack = [replace(v.parsed_sample(s.output(start)), frame=s.frame) for s in attack]
        checks = {}
        for mirror, side in ((False, "ordinary"), (True, "mirrored")):
            ours, balls = ([v.orient(s, mirror=mirror) for s in row] for row in (attack, track))
            goal, _ = v.past_net(balls[-1], arena)
            slot = v.slot_time(balls[-1], arena) if slot_read else None
            if (slot is None or goal) if slot_read else (not goal or goal < .20):
                break
            if not v.local_checks(ours, work["cars"], work["car"]) or not v.local_checks(balls, arena):
                break
            checks[side] = dict(unattended_goal_s=goal, slot_s=slot)
        if len(checks) != 2:
            counts["track not continuous"] += 1
            continue
        earliest = board.time - start if slot_read else 0
        for defender in v.placements(attack[0], track[0]):
            for mirror, side in ((False, "ordinary"), (True, "mirrored")):
                saved = v.save_check([v.orient(s, mirror=mirror) for s in track], v.orient(defender, mirror=mirror),
                                     work["saves"], work["player"], checks[side]["unattended_goal_s"] or 2.5,
                                     [v.orient(s, mirror=mirror) for s in attack], earliest)
                if saved is None:
                    break
                checks[side]["save_s"] = saved
            else:
                counts["kept"] += 1
                return dict(start=start, begin=begin, event=event, attack=attack, track=track, defender=defender,
                            checks=checks, board=board)
        counts["no save found"] += 1
    return None


def mine(path):
    v = work["v"]
    replay_id = path.name.removesuffix(".replay.json")
    meta = json.loads((path.parent / f"{replay_id}.json").read_bytes())
    tier, ranks = tier_of(meta)
    counts, rows, rejects = Counter(), [], []
    if tier is not None:
        origin, balls, cars = v.unpack(json.loads(path.read_bytes()))
        for ball in balls:
            for kind, event, attacker, score in sorted(v.candidate_events(ball, cars), key=lambda e: -e[-1]):
                counts[f"{kind} seen"] += 1
                before = Counter(counts)
                for slot_read in ((False, True) if kind == "backboard_rebound" else (False,)):
                    clip = clip_of(kind, event, attacker, ball, cars, slot_read, counts)
                    if not clip:
                        continue
                    start, track = clip["start"], clip["track"]
                    rows.append(dict(
                        objective="clear_slot_rebound" if slot_read else "prevent_goal", tier=v.TIERS[tier], situation=kind,
                        score=score,
                        source=dict(replay_id=replay_id, playlist=meta["playlist_id"], lobby_ranks=ranks,
                                    attacker_team=attacker.team, start_frame=track[0].frame, event_frame=event.frame,
                                    start_s=round(start - origin, 6), event_s=round(event.time - origin, 6)),
                        duration=track[-1].time, event_time=round(event.time - start, 6),
                        initiation_time=round(clip["begin"].time - start, 6), initiation_frame=clip["begin"].frame,
                        board_time=round(clip["board"].time - start, 6) if clip["board"] else None,
                        defender_start=dict(clip["defender"].output(clip["defender"].time), boost=60),
                        attacker=[s.output(0) for s in clip["attack"]], ball=[s.output(0) for s in track],
                        checks=clip["checks"]))
                    break
                else:
                    why = [key for key in counts if counts[key] > before[key]]
                    rejects.append(dict(situation=kind, tier=v.TIERS[tier], event_s=round(event.time - origin, 3),
                                        event_frame=event.frame, reason=", then ".join(why) or "no usable recording"))
    else:
        counts["lobby spans two difficulties"] += 1
    return dict(replay=replay_id, tier=tier, counts=counts, clips=rows, rejects=rejects)


def main():
    meshes, out, folders = sys.argv[1], Path(sys.argv[2]), [Path(p) for p in sys.argv[3:]]
    out.mkdir(parents=True, exist_ok=True)
    # The metadata is written last, so a download in progress is skipped.
    todo = [p for folder in folders for p in sorted(folder.glob("*.replay.json"))
            if (p.parent / (p.name.removesuffix(".replay.json") + ".json")).exists()
            and not (out / p.name.replace(".replay.json", ".clips.json")).exists()]
    with ProcessPoolExecutor(max(1, (os.cpu_count() or 4) - 4), initializer=prepare, initargs=(meshes,)) as pool:
        jobs = {pool.submit(mine, p): p for p in todo}
        for n, job in enumerate(as_completed(jobs), 1):
            result = job.result()
            (out / f"{result['replay']}.clips.json").write_text(json.dumps(result), encoding="utf-8")
    total, kept = Counter(), Counter()
    files = sorted(out.glob("*.clips.json"))
    for file in files:
        result = json.loads(file.read_bytes())
        total.update(result["counts"])
        kept.update((c["tier"], c["situation"]) for c in result["clips"])
    print(f"{len(todo)} new replays, {len(files)} in all")
    print(dict(total))
    for key, count in sorted(kept.items()):
        print(*key, count)


if __name__ == "__main__":
    main()
