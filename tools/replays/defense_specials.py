"""Find verified scoring mechanics for the focused aerial rotation."""
import json
import math
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from find_lab_shots import analyze_decoded
import sample_data

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT.parent / "build"


def find(path):
    try:
        shots = analyze_decoded(json.loads(path.read_bytes()), path)
        return [dict(file=path.name, **{k: shot[k] for k in ("kind", "goal_frame", "team", "split", "end")})
                for shot in shots if shot["kind"] in ("flipReset", "doubleTap")]
    except (ValueError, KeyError, TypeError):
        return []


def scan():
    paths = [p for folder in ("defense-replays", "ranked-doubles-study")
             for p in (BUILD / folder).glob("*.replay.json")]
    paths.sort()
    with ProcessPoolExecutor(5) as pool, (BUILD / "special-attacks.jsonl").open("w") as out:
        for rows in pool.map(find, paths):
            for row in rows:
                print(json.dumps(row), file=out, flush=True)


def screen(group):
    from mine_defense_takes import work, tier_of
    from defense_rotation import room, point
    from dataclasses import replace
    v = work["v"]
    name, shots = group
    path = next((BUILD / folder / name for folder in ("defense-replays", "ranked-doubles-study")
                 if (BUILD / folder / name).exists()), None)
    if not path:
        return []
    key = name.split(".")[0]
    meta = json.loads((path.parent / (key + ".json")).read_bytes())
    tier, ranks = tier_of(meta)
    if tier is None or tier == 0:
        return []
    origin, balls, cars = v.unpack(json.loads(path.read_bytes()))
    kept = []
    for shot in shots:
        split, end = shot["split"], shot["end"]
        kind = "flip_reset" if shot["kind"] == "flipReset" else "double_tap"
        ball = next((b for b in balls if b.times[0] <= split and b.times[-1] >= end - .1), None)
        if not ball:
            continue
        touches = []
        samples = ball.between(split - 2.3, end)
        for a, b in zip(samples, samples[1:]):
            if math.dist(a.vel, b.vel) < 120 or b.pos[2] < 145 or abs(b.pos[1]) > 5020:
                continue
            close = [(math.dist(c.nearest(b.time).pos, b.pos), i, c) for i, c in enumerate(cars)
                     if c.team == shot["team"] and c.times[0] <= b.time <= c.times[-1]]
            if close and min(close)[0] < 237:
                touches.append((b, min(close)[2]))
        if not touches:
            continue
        event, car = touches[-1]
        if event.time <= split + .06 or car.nearest(event.time).pos[2] < 150:
            continue
        if kind == "double_tap":
            before = [b for b, c in touches if c is car and b.time < split - .05]
            if not before or any(x.pos[2] < 48 for x in car.between(before[-1].time, event.time)):
                continue
        elif math.dist(car.nearest(split).pos, ball.nearest(split).pos) > 190:
            continue
        begin = v.initiation(car, event)
        if not begin or begin.time > split:
            continue
        if kind == "flip_reset":
            # Confirm the wheel-side approach on the same car as the final hit.
            c = car.nearest(split)
            x, y, z, w = c.quat
            up = (2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y))
            axis = v.unit(tuple(a-b for a,b in zip(c.pos, ball.nearest(split).pos)))
            if v.dot(up, axis) < .80:
                continue
        result = None
        for lead in (2.55, 2.7, 2.85, 3.0, 3.25, 3.5, 3.75, 4.0, 4.5, 1.65, 1.85, 2.15, 2.35):
            scene = v.scene(ball, car, begin, event.time + .085, lead, minimum=1.5)
            if not scene:
                continue
            start, attack, track = scene
            if any(math.dist(c.nearest(b.time).pos,b.pos) < 215 for b in ball.between(start, event.time + .085)
                   for c in cars if c is not car and c.times[0] <= b.time <= c.times[-1]):
                continue
            attack, track = [[replace(s, time=s.time-start) for s in series] for series in (attack, track)]
            data = dict(attacker=[s.output(0) for s in attack], ball=[s.output(0) for s in track])
            t = event.time - start
            if math.dist(point(data["attacker"], t), point(data["ball"], t)) > 235:
                continue
            for seat in v.placements(attack[0], track[0]):
                data["defender_start"] = dict(seat.output(0), boost=60)
                if not room(data):
                    continue
                checks = {}
                for mirror, side in ((False, "original"), (True, "mirrored")):
                    ours, bs = ([v.orient(s, mirror=mirror) for s in series] for series in (attack, track))
                    goal, _ = v.past_net(bs[-1], work["arena"])
                    if not goal or goal < .18 or not v.local_checks(ours, work["cars"], work["car"]) or not v.local_checks(bs, work["arena"]):
                        break
                    saved = v.save_check(bs, v.orient(seat, mirror=mirror), work["saves"], work["player"], goal, ours, .85)
                    if not saved:
                        break
                    checks[side] = dict(goal_after_release=goal, save_at=saved)
                if len(checks) == 2:
                    result = dict(**data, id=f"{kind}-{key[:8]}-{event.frame}", tier=tier, situation=kind,
                                  replay=key, playlist=meta["playlist_id"], ranks=ranks, start_frame=track[0].frame,
                                  goal_frame=shot["goal_frame"], event_frame=event.frame, event_time=t,
                                  initiation_time=begin.time-start, split=split-start, checks=checks)
                    break
            if result:
                kept.append(result)
                break
    return kept


def mine():
    from mine_defense_takes import prepare
    groups = {}
    for line in (BUILD / "special-attacks.jsonl").read_text().splitlines():
        shot = json.loads(line)
        if shot["file"].endswith(".json"):
            groups.setdefault(shot["file"], []).append(shot)
    with ProcessPoolExecutor(5, initializer=prepare, initargs=(str(BUILD / "rsmeshes"),)) as pool:
        clips = [c for group in pool.map(screen, groups.items()) for c in group]
    (BUILD / "aerial-candidates.json").write_text(json.dumps(clips))
    for c in clips:
        print(c["tier"], c["id"], c["checks"])


def emit():
    clips = json.loads((BUILD / "aerial-candidates.json").read_text())
    lines = ["#pragma once", "// Generated by tools/replays/defense_specials.py. See research/defense_specials.json.",
             '#include "DefenseRecordedTracks.h"', "namespace defense::recorded {"]

    def vec(values):
        return "{" + ", ".join(f"{x:.6f}f" for x in values) + "}"

    def row(s):
        x, y, z, w = s["quat"]
        return "{" + ", ".join([f"{s['time']:.6f}f", vec(s["pos"]), vec(s["vel"]),
                                vec(s["angVel"]), vec((w,x,y,z)), str(s["boosting"]).lower()]) + "}"

    def packed(s):
        x, y, z, w = s["quat"]
        values = [s["time"], *s["pos"], *s["vel"], *s["angVel"], w, x, y, z]
        return sample_data.pack([f"{n:.6f}" for n in values], s["boosting"])

    entries, evidence, arrays = [], [], []
    # Reviewed with DefensePools --specials. Pin the release set so a new
    # archive cannot promote an unscreened attack automatically.
    approved = {"flip_reset-07ee166c-635", "flip_reset-0e007ebe-13581", "flip_reset-15890152-5834",
                "double_tap-2560c52d-7783", "double_tap-4543b16b-8724"}
    for c in sorted(clips, key=lambda row: row["id"]):
        if c["id"] not in approved:
            continue
        i = len(entries)
        arrays += [(f"special_{key}{i}", [packed(s) for s in c[key]]) for key in ("attacker", "ball")]
        title = "Double Tap" if c["situation"] == "double_tap" else "Flip Reset"
        entries.append("    {" + ", ".join([json.dumps(c["id"]), json.dumps(title), str(c["tier"]),
            json.dumps(c["situation"]), json.dumps(c["replay"]), f"{c['ball'][-1]['time']:.6f}f",
            f"{c['event_time']:.6f}f", f"{c['initiation_time']:.6f}f", "false", row(c["defender_start"]),
            "60", f"special_attacker{i}", f"std::size(special_attacker{i})", f"special_ball{i}",
            f"std::size(special_ball{i})"]) + "},")
        evidence.append({k: v for k, v in c.items() if k not in ("attacker","ball")})
    if {c["id"] for c in evidence} != approved:
        raise ValueError("Reviewed aerial clips missing from the archive")
    lines += sample_data.write(ROOT / "src", "specials", arrays)
    lines.extend(["inline constexpr Scenario specials[]{", *entries, "};", "} // namespace defense::recorded", ""])
    (ROOT / "src/DefenseSpecials.h").write_text(chr(10).join(lines))
    (ROOT / "research/defense_specials.json").write_text(json.dumps(evidence, indent=2) + chr(10))


if __name__ == "__main__":
    {"scan": scan, "mine": mine, "emit": emit}[sys.argv[1]]()
