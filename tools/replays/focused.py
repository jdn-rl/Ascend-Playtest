"""Build the standalone Focused Defense replay catalog. Run with build/rsenv Python."""
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from dataclasses import replace
import argparse
import json
import math
from pathlib import Path
import pickle

from mine_defense_takes import prepare, work

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT.parent / "build"
CACHE = BUILD / "focused-tracks"
POOLS = ("defense-replays", "ranked-doubles-study", "defense-pipeline/replays", "focused-ranked")


def eligible():
    paths = {}
    for folder in POOLS:
        for path in sorted((BUILD / folder).glob("*.replay.json")):
            key = path.name.split(".")[0]
            metadata = path.parent / (key + ".json")
            if not metadata.exists():
                continue
            meta = json.loads(metadata.read_bytes())
            mode = meta["playlist_id"]
            if mode not in ("ranked-duels", "ranked-doubles"):
                continue
            ranks = [p.get("rank") for team in ("blue", "orange") for p in meta[team]["players"]]
            if len(ranks) == (2 if mode == "ranked-duels" else 4) and all(
                    r and r["tier"] >= (16 if mode == "ranked-duels" else 18) for r in ranks):
                paths[key] = path, mode, [r["name"].split(" Division")[0] for r in ranks]
    return paths


def cache(item):
    import verify_defense_tracks as v
    key, (path, mode, ranks) = item
    target = CACHE / (key + ".pickle")
    if not target.exists() or target.stat().st_mtime < path.stat().st_mtime:
        _, balls, cars = v.unpack(json.loads(path.read_bytes()))
        target.write_bytes(pickle.dumps((mode, ranks, balls, cars), protocol=5))
        return key, sum(s.dodging for c in cars for s in c.samples)


def run_cache():
    CACHE.mkdir(exist_ok=True)
    with ProcessPoolExecutor(4) as pool:
        for result in pool.map(cache, eligible().items()):
            if result:
                print(*result, flush=True)


def up(c):
    x, y, z, w = c.quat
    return 2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y)


def classify(ball, cars):
    v = work["v"]
    touches = []
    boards = []
    for a, b in zip(ball.samples, ball.samples[1:]):
        if abs(b.pos[1]) > 4780 and b.pos[2] > 560 and a.vel[1]*b.vel[1] < 0:
            boards.append(b)
        if math.dist(a.vel, b.vel) < 70 or b.time-a.time > .13 or b.pos[2] < 115:
            continue
        nearby = [(math.dist(c.nearest(b.time).pos, b.pos), i, c) for i, c in enumerate(cars)
                  if c.times[0] <= b.time <= c.times[-1]]
        if not nearby or min(nearby)[0] > 242:
            continue
        _, _, car = min(nearby)
        touches.append((b, car))
        sign = 1 if car.team == 0 else -1
        if sign*b.vel[1] < 250 or abs(b.pos[1]) > 5110:
            continue
        goal, _ = v.past_net(v.orient(b, car.team == 0), work["arena"])
        if not goal or goal < .09:
            continue
        t = b.time
        history = car.between(t-4, t+.07)
        if not history:
            continue
        roof = [s for s in history if s.pos[2] >= 1995 and up(s)[2] < -.8]
        if roof and all(s.pos[2] > 65 for s in history if s.time > roof[-1].time):
            yield "ceiling", b, car, roof[-1], roof[0], goal
        board = [s for s in boards if .065 < t-s.time < 2.75 and s.pos[1]*sign > 4780]
        if board and car.nearest(t).pos[2] > 120:
            first = [s for s, c in touches if c is car and .065 < board[-1].time-s.time < 3.3]
            if first and all(s.pos[2] > 60 for s in car.between(first[-1].time, t)):
                yield "double", b, car, first[-1], board[-1], goal
        flips = [s for i, s in enumerate(history) if i and s.dodging and not history[i-1].dodging]
        if not flips:
            continue
        flip = flips[-1]
        carry = [s for s in car.between(t-1.3, flip.time) if s.pos[2] < 45 and
                 85 < ball.nearest(s.time).pos[2]-s.pos[2] < 175 and
                 math.dist(ball.nearest(s.time).pos[:2], s.pos[:2]) < 110]
        if len(carry) >= 4 and -.065 < t-flip.time < .38 and math.hypot(*b.vel) > 1800:
            yield "flick", b, car, carry[-1], flip, goal
        for s in reversed(history):
            if not .08 < flip.time-s.time < 2.2 or not 280 < s.pos[2] < 1750:
                continue
            p = ball.nearest(s.time)
            d = math.dist(p.pos, s.pos)
            if not 80 < d < 166 or v.dot(up(s), tuple(x-y for x,y in zip(s.pos,p.pos)))/d < .86:
                continue
            if any(q.pos[2] < 55 or q.pos[2] > 1990 or abs(q.pos[0]) > 4040 or abs(q.pos[1]) > 5060
                   for q in car.between(flip.time-1.32, flip.time)):
                continue
            close = [q for q in car.between(s.time-1.7, s.time-.12) if q.pos[2] > 150 and
                     math.dist(q.pos,ball.nearest(q.time).pos) < 320]
            if len(close) >= 4:
                yield "reset", b, car, s, flip, goal
                break


def scan(key):
    mode, ranks, balls, cars = pickle.loads((CACHE / (key+".pickle")).read_bytes())
    rows = []
    for i, ball in enumerate(balls):
        for kind, event, car, key_touch, other, goal in classify(ball, cars):
            rows.append(dict(kind=kind, replay=key, mode=mode, ranks=ranks, ball=i, car=cars.index(car),
                             event=event.time, frame=event.frame, key_touch=key_touch.time, other=other.time,
                             goal=goal, speed=round(math.hypot(*event.vel))))
    return rows


def run_scan():
    with ProcessPoolExecutor(4, initializer=prepare, initargs=(str(BUILD/"rsmeshes"),)) as pool:
        keys = [key for key in eligible() if (CACHE / (key + ".pickle")).exists()]
        rows = [r for group in pool.map(scan, keys) for r in group]
    (BUILD/"focused-scan.json").write_text(json.dumps(rows, indent=2))
    print(Counter(r["kind"] for r in rows))


def opening_events(ball, car, row):
    """Find the takeoff and the first control leading into the finish."""
    v = work["v"]
    kind, key = row["kind"], row["key_touch"]
    limit = row["other"] if kind == "ceiling" else key
    if kind == "flick":
        def carrying(s):
            b = ball.nearest(s.time)
            return (v.grounded(s) and 75 < b.pos[2] - s.pos[2] < 210
                    and math.dist(b.pos[:2], s.pos[:2]) < 130)

        # Walk back from the flick to the catch, including brief repositioning
        # under the ball. A clip that reaches the trace boundary is ambiguous.
        last = key
        for s in reversed(car.between(key - 12, key)):
            if last - s.time > .28:
                return last, last
            if carrying(s):
                last = s.time
        return None

    floor = next((s for s in reversed(car.between(limit - 9, limit))
                  if v.grounded(s) and up(s)[2] > .9 and abs(s.vel[2]) < 110), None)
    if floor is None:
        return None
    return floor.time, key


def defender_at(track, time, ball_frame):
    """Read the pose on the ball frame, interpolating missing replication samples."""
    v = work["v"]
    nearest = track.nearest(time)
    if nearest.frame == ball_frame:
        return nearest
    i = v.bisect_left(track.times, time)
    if not 0 < i < len(track.samples):
        return None
    a, b = track.samples[i-1:i+1]
    if b.time - a.time > .11:
        return None
    u = (time - a.time) / (b.time - a.time)

    def mix(p, q):
        return tuple(x + u * (y-x) for x, y in zip(p, q))

    q = b.quat if v.dot(a.quat,b.quat) >= 0 else tuple(-x for x in b.quat)
    return replace(nearest, frame=ball_frame, time=time, pos=mix(a.pos,b.pos), vel=mix(a.vel,b.vel),
                   quat=v.unit(mix(a.quat,q)), angVel=mix(a.angVel,b.angVel))


def pre_possession_clearance(ball, attack, seat, possession):
    # An upper bound on defender travel in any direction. The extra room
    # covers hitbox reach and interpolation between the replay samples.
    return min(math.dist(seat.pos, sample.pos) - (300 + 2350 * max(0, sample.time))
               for track in (ball, attack) for sample in track if 0 <= sample.time <= possession + .04)


def screen(row, move_defender=False):
    v = work["v"]
    mode, ranks, balls, cars = pickle.loads((CACHE/(row["replay"]+".pickle")).read_bytes())
    ball, car = balls[row["ball"]], cars[row["car"]]
    t, kind, key = row["event"], row["kind"], row["key_touch"]
    turn = car.team == 0
    events = opening_events(ball, car, row)
    if events is None:
        return dict(**row, rejects={"undetermined_setup": 1})
    setup, key_or_catch = events
    rejects = Counter()
    visited = set()
    leads = (1.5, 1.25, 1, .85, .7, .55, .4, .3, .22)
    if kind == "double":
        leads += tuple(i / 30 for i in range(7, 100))
    # Also allow the beginning of the setup when the original defender
    # remains too close from every earlier opening. Leave a full read window.
    leads += (0, -.10, -.20, -.30, -.40, -.50)
    for lead in leads:
        opening = ball.nearest(setup-lead)
        start = opening.time
        if start in visited:
            continue
        visited.add(start)
        first = car.nearest(start)
        if abs(first.time-start) > .045:
            continue
        if lead > 0:
            if start >= setup-.18 or not v.grounded(first):
                rejects["opening"] += 1
                continue
            if math.dist(first.pos, opening.pos) < 215:
                rejects["already_controlled"] += 1
                continue
        else:
            read_until = row["other"] if kind == "flick" else key
            if min(read_until, key) - start < 1.0 or (kind == "ceiling" and start >= row["other"]):
                rejects["late_opening"] += 1
                continue
            if kind == "flick" and (not v.grounded(first) or math.dist(first.pos, opening.pos) > 215):
                continue
        defenders = [defender_at(c, start, opening.frame) for c in cars if c.team != car.team
                     and c.times[0] <= start <= c.times[-1]]
        defenders = [v.orient(d, turn) for d in defenders if d]
        if not defenders:
            rejects["absent"] += 1
            continue
        seat = min(defenders, key=lambda s: math.dist(s.pos, (0,-5120,0)))
        if not v.grounded(seat) or (not move_defender and math.dist(seat.pos,v.orient(opening, turn).pos) < 900):
            rejects["seat"] += 1
            continue
        seat = replace(seat, time=0, boost=255)
        bs = ball.between(start, t+.075)
        if any(math.dist(c.nearest(b.time).pos,b.pos) < 190 for b in bs for c in cars if c is not car
               and c.times[0] <= b.time <= c.times[-1]):
            rejects["interference"] += 1
            continue
        attack = v.reconcile(car.between(start-.12, bs[-1].time+.12), True)
        track = v.reconcile(bs, False, .082)
        if not attack or not track or attack[0].time > start or attack[-1].time < bs[-1].time:
            rejects["continuity"] += 1
            continue
        attack, track = [[replace(v.orient(s,turn),time=s.time-start) for s in series]
                         for series in (attack,track)]
        # For aerials the first close approach on the entry can precede
        # takeoff, such as the touch that sends a ball up the sidewall.
        reach = v.Track(attack)
        possession = next((b.time for b in track if math.dist(b.pos, reach.nearest(b.time).pos) < 220),
                          key_or_catch - start)
        protected_until = max(.35, possession + .12)
        replay_seat = seat
        seats = [seat]
        if move_defender:
            # Give the last man more recovery space along the route to goal.
            # Only try this after exhausting the unchanged replay starts.
            seats = [replace(seat, pos=(seat.pos[0]*(1-f), seat.pos[1]*(1-f)-4950*f, seat.pos[2]))
                     for f in (.25, .50, .75, 1.0)]
        for seat in seats:
            clearance = pre_possession_clearance(track, attack, seat, protected_until)
            if clearance < 0:
                rejects["early_challenge"] += 1
                continue
            checks = {}
            for mirror, side in ((False, "original"), (True, "mirrored")):
                ours, bs = ([v.orient(s, mirror=mirror) for s in series] for series in (attack,track))
                goal, _ = v.past_net(bs[-1], work["arena"])
                if not goal:
                    rejects["goal"] += 1
                    break
                if not v.local_checks(ours, work["cars"], work["car"], rejects) or not v.local_checks(bs, work["arena"], None, rejects):
                    break
                saved = keeper(bs, v.orient(seat,mirror=mirror),goal,ours,kind in ("double","ceiling"), possession)
                if not saved:
                    rejects["save"] += 1
                    break
                checks[side] = dict(goal_after_release=goal,save_at=saved)
            if len(checks)==2:
                return dict(**row, id=f"{kind}-{row['replay'][:8]}-{row['frame']}", start=start,
                            start_frame=opening.frame, defender_start=seat.output(0),
                            setup=setup, possession=start+possession, protected_until=start+protected_until,
                            defender_offset=round(math.dist(seat.pos, replay_seat.pos),1),
                            replay_defender=replay_seat.output(0),
                            opening_clearance=round(clearance,1),
                            opening="approach" if lead > 0 else "early_setup", attacker_start_height=round(first.pos[2],1),
                            attacker=[s.output(0) for s in attack], ball_track=[s.output(0) for s in track],
                            checks=checks)
    if kind == "double" and not move_defender and rejects["early_challenge"]:
        return screen(row, move_defender=True)
    return dict(**row, rejects=dict(rejects))


def run_screen():
    with ProcessPoolExecutor(4, initializer=prepare, initargs=(str(BUILD/"rsmeshes"),)) as pool:
        rows = list(pool.map(screen, json.loads((BUILD/"focused-scan.json").read_bytes())))
    (BUILD/"focused-screen.json").write_text(json.dumps(rows))
    print(Counter(r["kind"] for r in rows if "checks" in r))
    for r in rows:
        if r["kind"] in ("double","ceiling"):
            print(r["kind"], r["replay"][:8], r.get("rejects", r.get("checks")))


def keeper(bs, seat, goal, attack, thorough=False, possession=0):
    """Try a delayed interception on the recorded approach or on the final flight."""
    import RocketSim as rs
    v, arena, car = work["v"], work["saves"], work["player"]
    poses, opponent = [], v.Track(attack)
    track = v.Track(bs)
    for tick in range(math.ceil(bs[-1].time*120)):
        t = tick/120
        i = max(1, v.bisect_left(track.times, t))
        a,b = bs[i-1:i+1]
        u = (t-a.time)/(b.time-a.time)
        def mix(x,y):
            return tuple(p+(q-p)*u for p,q in zip(x,y))
        poses.append(v.sim_state(rs.BallState(),replace(a,pos=mix(a.pos,b.pos),vel=mix(a.vel,b.vel),
                                                        angVel=mix(a.angVel,b.angVel))))
    free = work["arena"]
    free.reset_kickoff(0)
    free.ball.set_state(v.sim_state(rs.BallState(),bs[-1]))
    flight = []
    for _ in range(round(goal*120)):
        flight.append(free.ball.get_state())
        free.step(1)
    path = poses+flight
    offsets = (18, 38, 6, 65, 95, 130, 165, 210)
    if thorough:
        offsets = range(4,min(240,len(path)-40),9)
    for ahead in offsets:
        hit_at = len(path)-ahead
        if hit_at < 45:
            continue
        target = path[hit_at].pos
        if target.z > 1250:
            continue
        actions = [(24,1), (42, .8), (24,1.3), (65,1), (24,0), (24,.65)]
        if thorough:
            actions.extend((delay,lift) for delay in range(12, min(160,hit_at),15)
                           for lift in (.48,.85,1.24,1.6))
        for delay, lift in actions:
            arena.reset_kickoff(0)
            state = v.sim_state(rs.CarState(), seat)
            state.boost, state.is_on_ground = 100, True
            car.set_state(state)
            baseline = arena.orange_score
            jump = hit_at-round(min(140, max(0,(target.z-105)*.13+12))*lift)
            hit = None
            for tick in range(len(path)+360):
                if hit is None and tick < len(poses):
                    arena.ball.set_state(poses[tick])
                if tick == len(poses) and hit is None:
                    arena.ball.set_state(flight[0])
                if tick%3 == 0:
                    s = car.get_state()
                    if hit is None and tick < len(poses) and math.dist(
                            s.pos.as_tuple(), opponent.nearest(tick/120).pos)<175:
                        break
                    error = math.remainder(math.atan2(target.y-s.pos.y,target.x-s.pos.x)-s.rot_mat.as_angle().yaw,2*math.pi)
                    gap = math.hypot(target.x-s.pos.x,target.y-s.pos.y)
                    j = tick-jump
                    controls = rs.CarControls(throttle=1 if gap>200 else 0, steer=max(-1,min(1,3*error)),
                        boost=(abs(error)<.55 and gap>400) or (j>=15 and target.z>450),
                        handbrake=abs(error)>1.4, jump=0<=j<22 or (28<=j<31 and target.z>330),
                        pitch=1 if 0<=j<15 and target.z>400 else (-1 if 15<=j<24 and target.z>400 else 0))
                    car.set_controls(controls if tick>=delay and hit is None else rs.CarControls())
                arena.step(1)
                if arena.orange_score != baseline:
                    break
                if hit is None and car.get_state().ball_hit_info.is_valid:
                    if tick < max(delay,40,math.ceil(possession*120)):
                        break
                    hit = (tick+1)/120
                    car.set_controls(rs.CarControls())
                if hit is None and tick >= len(path):
                    break
            else:
                if hit and arena.ball.get_state().pos.y > -3450:
                    return hit
    return None


# One source possession per entry. The order also defines the four menu sections.
PICKS = {
    "Double Taps": ("double-07ee166c-11509", "double-157e806e-12455", "double-4f0f70f7-9845",
                    "double-826b3ce2-523", "double-f4ce1eea-13955"),
    "Air Dribble Flip Resets": ("reset-0e007ebe-13581", "reset-4a1a9516-2843", "reset-770d4348-4581",
                                "reset-999229ff-11114", "reset-4546e7fe-4740"),
    "Flicks": ("flick-53ec2730-12315", "flick-98b03ee9-705", "flick-4f0f70f7-5881",
               "flick-31f0675f-3944", "flick-1b41a8d5-629"),
    "Ceiling Shots": ("ceiling-183e28ad-7299", "ceiling-4032deb5-4319", "ceiling-70c56670-596",
                      "ceiling-d1e9052e-3661", "ceiling-dddacaa3-5590"),
}


def emit():
    import RocketSim as rs
    import sample_data
    prepare(str(BUILD/"rsmeshes"))
    arena, v = work["arena"], work["v"]
    rows = {r["id"]: r for r in json.loads((BUILD/"focused-screen.json").read_bytes()) if "id" in r}
    arrays, entries, evidence, guides = [], [], [], []

    def packed(s):
        x,y,z,w = s["quat"]
        return sample_data.pack([s["time"],*s["pos"],*s["vel"],*s["angVel"],w,x,y,z],s["boosting"])

    def vec(values):
        return "{" + ", ".join(f"{n:.8f}f" for n in values) + "}"

    eligible_replays = eligible()
    for category, ids in PICKS.items():
        for name in ids:
            r = rows[name]
            assert r["replay"] in eligible_replays and r["ranks"] == eligible_replays[r["replay"]][2]
            assert all(e["replay"] != r["replay"] or abs(e["event"]-r["event"]) > 5 for e in evidence)
            i = len(entries)
            assert r["checks"].keys() == {"original", "mirrored"}
            assert r["setup"] <= r["key_touch"] < r["event"]
            assert r["start"] < r["key_touch"] and r["opening_clearance"] >= 0
            if r["opening"] == "early_setup":
                assert r["start"] <= r["setup"] + .54 and r["key_touch"] - r["start"] >= 1.0
            else:
                assert r["start"] < r["setup"] and r["attacker_start_height"] < 36
            for k in ("attacker","ball_track"):
                arrays.append((f"fd_{k}{i}", [packed(s) for s in r[k]]))
            seat = r["defender_start"]
            x,y,z,w = seat["quat"]
            defender = "{0.f, " + ", ".join(vec(a) for a in (
                seat["pos"], seat["vel"], seat["angVel"], (w,x,y,z))) + ", false}"
            entries.append("    {" + ", ".join([json.dumps(name),json.dumps(category),"2",
                json.dumps(r["kind"]),json.dumps(r["replay"]),f'{r["ball_track"][-1]["time"]:.6f}f',
                f'{r["event"]-r["start"]:.6f}f', f'{r["key_touch"]-r["start"]:.6f}f',
                "false",defender,"100", f"fd_attacker{i}", f"std::size(fd_attacker{i})",
                f"fd_ball_track{i}",f"std::size(fd_ball_track{i})"]) + "},")
            evidence.append({k:x for k,x in r.items() if k not in ("ball_track","attacker")})
            # Unoccupied standard arena, initial state only. Spin affects bounces.
            b = r["ball_track"][0]
            arena.reset_kickoff(0)
            arena.ball.set_state(v.sim_state(rs.BallState(),v.Sample(0,0,**{k:x for k,x in b.items() if k!="time"},boost=0)))
            points = []
            for _ in range(12):
                arena.step(5)
                points.append(vec(arena.ball.get_state().pos.as_tuple()))
            guides.append("    {{" + ", ".join(points) + "}},")
    lines = ["// Generated by tools/replays/focused.py emit", "#pragma once",
             '#include "DefenseRecordedTracks.h"', "namespace defense::recorded {"]
    lines += sample_data.write(ROOT/"src","focused",arrays)
    lines += ["inline constexpr Scenario focusedShots[]{",*entries,"};",
              "inline constexpr std::array<training::Position, 12> focusedGuides[]{",*guides,"};",
              "} // namespace defense::recorded",""]
    (ROOT/"src/FocusedShots.h").write_text(chr(10).join(lines))
    (ROOT/"research/focused_shots.json").write_text(json.dumps(evidence,indent=2)+chr(10))


def check_routes():
    """A neutral start and a straight boost rush, with no steering or jumping."""
    import RocketSim as rs
    prepare(str(BUILD/"rsmeshes"))
    v, arena, car = work["v"], work["saves"], work["player"]
    rows = {r["id"]: r for r in json.loads((BUILD/"focused-screen.json").read_bytes()) if "id" in r}
    reports = []
    for names in PICKS.values():
        for name in names:
            r = rows[name]
            def sample(s):
                return v.Sample(frame=0,boost=255,**s)
            for mirror in (False,True):
                bs = [v.orient(sample(s),mirror=mirror) for s in r["ball_track"]]
                attacker = v.Track([v.orient(sample(s),mirror=mirror) for s in r["attacker"]])
                goal, _ = v.past_net(bs[-1],work["arena"])
                assert goal
                report = [name, "mirror" if mirror else "original", f"{goal:.3f}"]
                for rush in (False, True):
                    arena.reset_kickoff(0)
                    baseline = arena.orange_score
                    state = v.sim_state(rs.CarState(), v.orient(sample(r["defender_start"]),mirror=mirror))
                    state.boost, state.is_on_ground = 100, True
                    car.set_state(state)
                    car.set_controls(rs.CarControls(throttle=float(rush),boost=rush))
                    i = 1
                    result = "miss"
                    for tick in range(math.ceil((bs[-1].time+goal+.3)*120)):
                        t = tick/120
                        if tick <= math.ceil(bs[-1].time*120):
                            while i+1 < len(bs) and bs[i].time < t:
                                i += 1
                            a,b = bs[i-1:i+1]
                            u = min(1,(t-a.time)/(b.time-a.time))
                            pos = tuple(x+(y-x)*u for x,y in zip(a.pos,b.pos))
                            arena.ball.set_state(v.sim_state(rs.BallState(),replace(b,pos=pos)))
                            if math.dist(car.get_state().pos.as_tuple(),attacker.nearest(t).pos)<175:
                                result = f"near-car@{t:.2f}"
                                break
                        arena.step(1)
                        if car.get_state().ball_hit_info.is_valid:
                            result = f"contact@{t:.2f}"
                            break
                        if arena.orange_score > baseline:
                            result = "goal"
                            break
                    report.append(result)
                reports.append(" ".join(report))
    print(chr(10).join(reports))
    for line in reports:
        name, side, goal_time, coast, rush = line.split()
        protected_for = rows[name]["protected_until"] - rows[name]["start"]
        if coast != "goal" or ("@" in rush and float(rush.split("@")[1]) <= protected_for):
            raise ValueError(f"Opening challenge or passive stop: {line}")


if __name__ == "__main__":
    steps = dict(cache=run_cache, scan=run_scan, screen=run_screen, routes=check_routes, emit=emit)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("step", choices=steps)
    steps[parser.parse_args().step]()
