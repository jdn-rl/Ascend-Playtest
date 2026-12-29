"""Mine the local ranked Duel archive and verify the exported Defense tracks.

Run with 64-bit CPython 3.11: python -B AscendTraining/tests/verify_defense_tracks.py
Search ranked Duel first, then Doubles, using both local rrrocket archives.
"""
import argparse
from bisect import bisect_left
from collections import Counter, defaultdict
from dataclasses import dataclass, replace
import json
import math
from pathlib import Path
import sys

PROJECT = Path(__file__).resolve().parents[1]
BUILD = PROJECT.parent / "build"
sys.path.insert(0, str(BUILD / "simlib"))
import RocketSim as rs

MESHES = BUILD / "rlgym/rlgym/rocket_league/sim/collision_meshes"
TIERS = ("Beginner", "Intermediate", "Advanced")
SITUATIONS = ("ground_carry_flick", "air_dribble", "direct_shot",
              "corner_wall_clear", "backboard_rebound")


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def unit(values):
    length = math.hypot(*values)
    return tuple(x / length for x in values)


def vec(data, scale=1):
    return tuple(data.get(axis, 0) * scale for axis in "xyz")


@dataclass(frozen=True)
class Sample:
    frame: int
    time: float
    pos: tuple
    vel: tuple
    quat: tuple
    angVel: tuple
    boosting: bool
    boost: float
    dodging: bool = False

    def output(self, origin):
        return {
            "time": round(self.time - origin, 6),
            "pos": self.pos,
            "vel": self.vel,
            "quat": [round(q, 8) for q in self.quat],
            "angVel": self.angVel,
            "boosting": self.boosting,
        }


class Track:
    def __init__(self, samples, team=None):
        self.samples = samples
        self.times = [s.time for s in samples]
        self.team = team

    def nearest(self, time):
        i = bisect_left(self.times, time)
        options = self.samples[max(0, i - 1):i + 1]
        return min(options, key=lambda s: abs(time - s.time))

    def between(self, start, end):
        return self.samples[bisect_left(self.times, start):bisect_left(self.times, end + 1e-7)]


def unpack(replay):
    frames = replay["network_frames"]["frames"]
    objects = replay["objects"]
    active, car_pri, pri_team, boost_car = {}, {}, {}, {}
    boost, boosting, samples, kinds = {}, {}, defaultdict(list), {}
    dodge_car, dodging = {}, {}
    for index, frame in enumerate(frames):
        for actor in frame["deleted_actors"]:
            active.pop(actor, None)
        for actor in frame["new_actors"]:
            key = (actor["actor_id"], index)
            active[key[0]] = key
            kinds[key] = objects[actor["object_id"]]
        for update in frame["updated_actors"]:
            actor = active.get(update["actor_id"])
            if actor is None:
                continue
            name = objects[update["object_id"]]
            data = update["attribute"]
            if name == "Engine.Pawn:PlayerReplicationInfo":
                car_pri[actor] = data["ActiveActor"]["actor"]
            elif name == "Engine.PlayerReplicationInfo:Team":
                team = kinds.get(active.get(data["ActiveActor"]["actor"]), "")
                if team in ("Archetypes.Teams.Team0", "Archetypes.Teams.Team1"):
                    pri_team[actor[0]] = int(team[-1])
            elif kinds[actor].endswith("CarComponent_Dodge"):
                if name.endswith(":Vehicle"):
                    dodge_car[actor] = active.get(data["ActiveActor"]["actor"])
                elif name.endswith(":ReplicatedActive") and dodge_car.get(actor) is not None:
                    dodging[dodge_car[actor]] = bool(data["Byte"] & 1)
            elif kinds[actor].endswith("CarComponent_Boost"):
                if name.endswith(":Vehicle"):
                    boost_car[actor] = active.get(data["ActiveActor"]["actor"])
                elif boost_car.get(actor) is not None:
                    car = boost_car[actor]
                    if name.endswith(":ReplicatedActive"):
                        boosting[car] = bool(data["Byte"] & 1)
                    elif name.endswith(":ReplicatedBoost"):
                        boost[car] = data["ReplicatedBoost"]["boost_amount"]
                    elif name.endswith(":ReplicatedBoostAmount"):
                        boost[car] = data["Byte"]
            elif "RigidBody" in data and (kinds[actor].startswith("Archetypes.Ball.Ball_Default")
                                           or kinds[actor] == "Archetypes.Car.Car_Default"):
                body = data["RigidBody"]
                q = tuple(body["rotation"][axis] for axis in "xyzw")
                if math.hypot(*q) < .99:
                    continue
                q = unit(q)
                old = samples[actor]
                if old and old[-1].time >= frame["time"]:
                    continue
                if old and dot(old[-1].quat, q) < 0:
                    q = tuple(-x for x in q)
                old.append(Sample(index, frame["time"], vec(body["location"]),
                                  vec(body["linear_velocity"] or {}), q,
                                  vec(body["angular_velocity"] or {}, .01),
                                  boosting.get(actor, False), boost.get(actor, -1), dodging.get(actor, False)))
    balls, cars = [], []
    for actor, track in samples.items():
        if len(track) < 20:
            continue
        if kinds[actor].startswith("Archetypes.Ball."):
            balls.append(Track(track))
        elif car_pri.get(actor) in pri_team:
            cars.append(Track(track, pri_team[car_pri[actor]]))
    return frames[0]["time"], stitch(balls), stitch(cars)


def stitch(tracks):
    """rrrocket keyframes respawn actors about every ten seconds. Only join
    unique same-team continuations with matching position, speed and attitude."""
    merged = []
    for track in sorted(tracks, key=lambda track: track.times[0]):
        b = track.samples[0]
        matches = []
        for tail in merged:
            a = tail.samples[-1]
            dt = b.time - a.time
            if tail.team != track.team or not 0 < dt < .135:
                continue
            predicted = tuple(x+v*dt for x,v in zip(a.pos,a.vel))
            if (math.dist(predicted,b.pos)<55 and math.dist(a.vel,b.vel)<350
                    and abs(dot(a.quat,b.quat))>.95):
                matches.append(tail)
        if len(matches)==1:
            tail = matches[0]
            tail.samples.extend(track.samples)
            tail.times.extend(track.times)
        else:
            merged.append(track)
    return merged


def orient(s, turn=False, mirror=False):
    x, y, z, w = s.quat
    if turn:
        x, y, z, w = -y, x, w, -z
    if mirror:
        # Match training::mirrorQuatX, converted from wxyz to xyzw.
        x, y, z, w = -y, -x, w, z
    sx, sy = (-1, -1) if turn else (1, 1)
    mx = -1 if mirror else 1
    return replace(s, pos=(sx * mx * s.pos[0], sy * s.pos[1], s.pos[2]),
                   vel=(sx * mx * s.vel[0], sy * s.vel[1], s.vel[2]),
                   quat=(x, y, z, w),
                   angVel=(sx * s.angVel[0], sy * mx * s.angVel[1], mx * s.angVel[2]))


def forward(q):
    x, y, z, w = q
    return (1 - 2 * (y*y + z*z), 2 * (x*y + w*z), 2 * (x*z - w*y))


def sim_state(state, sample):
    x, y, z, w = sample.quat
    fx, fy, fz = forward(sample.quat)
    yaw = math.atan2(fy, fx)
    pitch = math.asin(max(-1, min(1, fz)))
    roll = -math.atan2(2 * (y*z + w*x), 1 - 2 * (x*x + y*y))
    state.pos = rs.Vec(*sample.pos)
    state.vel = rs.Vec(*sample.vel)
    state.ang_vel = rs.Vec(*sample.angVel)
    state.rot_mat = rs.Angle(yaw, pitch, roll).as_rot_mat()
    return state


def reconcile(samples, is_car, window=.16):
    """Reduce replication-clock jitter using neighboring pose and velocity samples."""
    for a, b in zip(samples, samples[1:]):
        dt = b.time - a.time
        if (not 0 < dt <= (.165 if is_car else .135)
                or math.dist(a.pos, b.pos) > dt * max(math.hypot(*a.vel), math.hypot(*b.vel)) + 94):
            return None  # An actor reset or a missing segment cannot be repaired.
    output = []
    for i, s in enumerate(samples):
        nearby = [p for p in samples[max(0, i - 5):i + 6] if abs(p.time - s.time) < window]
        weights = [1 - abs(p.time - s.time) / (window + .01) for p in nearby]
        position = tuple(round(sum(
            w * (p.pos[axis] + (s.time - p.time) * (p.vel[axis] + s.vel[axis]) / 2)
            for w, p in zip(weights, nearby)
        ) / sum(weights), 4) for axis in range(3))
        rotations = [(p.quat, w if dot(s.quat, p.quat) >= 0 else -w) for w, p in zip(weights, nearby)]
        q = unit(tuple(sum(q[axis] * w for q, w in rotations) for axis in range(4)))
        if math.dist(position, s.pos) > 46:
            return None
        output.append(replace(s, pos=position, quat=q))
    return output


def local_checks(samples, arena, car=None, rejected=None):
    def fail(reason):
        if rejected is not None:
            rejected[reason] += 1
        return None
    max_gap = max_residual = max_angle = 0
    steering_samples = heading_samples = 0
    arena.reset_kickoff(0)
    if car:
        arena.ball.set_state(rs.BallState(pos=rs.Vec(0, 0, 1800)))
    for a, b in zip(samples, samples[1:]):
        dt = b.time - a.time
        speed = math.hypot(*a.vel)
        if not (0 < dt <= (.165 if car else .135)):
            return fail("gap")
        if speed > (2400 if car else 6100) or a.pos[2] < (0 if car else 85):
            return fail("speed_or_z")
        bound = max(speed, math.hypot(*b.vel)) * dt + (24 if car else 27)
        if math.dist(a.pos, b.pos) > bound:
            return fail("displacement")
        angle = 2 * math.acos(min(1, abs(dot(a.quat, b.quat))))
        if angle > (.34 if car else .27) + dt * max(
                math.hypot(*a.angVel), math.hypot(*b.angVel)):
            return fail("quaternion_step")
        if car:
            state = sim_state(rs.CarState(), a)
            state.is_on_ground = grounded(a)
            state.boost = max(0, a.boost) * 100 / 255
            car.set_state(state)
            car.set_controls(rs.CarControls(boost=a.boosting))
            if grounded(a) and speed > 450:
                steering_samples += 1
                # A reverse recovery is valid. Broadside net corrections are suspect.
                heading_samples += abs(dot(forward(a.quat), a.vel)) / speed > .66
        else:
            arena.ball.set_state(sim_state(rs.BallState(), a))
        arena.step(max(1, round(dt * 120)))
        predicted = car.get_state() if car else arena.ball.get_state()
        residual = math.dist(b.pos, predicted.pos.as_tuple())
        # An unmodeled touch, dodge, or control input can change velocity inside this gap.
        impulse = math.dist(a.vel, b.vel)
        if residual > (24 if car else 26) + dt * (220 + .65 * impulse):
            return fail("residual")
        max_gap = max(max_gap, dt)
        max_residual = max(max_residual, residual)
        max_angle = max(max_angle, angle)
    if steering_samples >= 6 and heading_samples / steering_samples < .70:
        return fail("heading")
    return dict(samples=len(samples), max_sample_gap_s=round(max_gap, 5),
                max_rocket_sim_position_error_uu=round(max_residual, 3),
                max_quaternion_step_deg=round(math.degrees(max_angle), 2),
                ground_heading_samples=steering_samples, ground_aligned_samples=heading_samples)


def grounded(s):
    return s.pos[2] < 36 and abs(forward(s.quat)[2]) < .27


def past_net(threat, arena):
    arena.reset_kickoff(0)
    score = arena.orange_score
    arena.ball.set_state(sim_state(rs.BallState(), threat))
    old = arena.ball.get_state()
    rebound = None
    for tick in range(1, 481):
        arena.step(1)
        b = arena.ball.get_state()
        if b.pos.y < -4920 and b.pos.z > 585 and old.vel.y < -90 and b.vel.y > 90:
            rebound = (tick / 120, b.pos.as_tuple())
        if arena.orange_score > score:
            return tick / 120, rebound
        old = b
    return None, rebound


def reaches_goal(sample, arena):
    arena.reset_kickoff(0)
    score = arena.orange_score
    arena.ball.set_state(sim_state(rs.BallState(), sample))
    arena.step(480)
    return arena.orange_score > score


def slot_time(sample, arena):
    """A rebound is threatening when it descends in front of the mouth."""
    arena.reset_kickoff(0)
    arena.ball.set_state(sim_state(rs.BallState(),sample))
    for tick in range(0, 241, 4):
        state = arena.ball.get_state()
        if (abs(state.pos.x) < 1400 and -5010 < state.pos.y < -3150 and
                90 < state.pos.z < 550 and state.vel.z < -80):
            return tick / 120
        arena.step(4)
    return None


def candidate_events(ball, cars):
    touches = []
    boards = {0: [], 1: []}
    for a, b in zip(ball.samples, ball.samples[1:]):
        direction = 1 if b.pos[1] > 0 else -1
        if (abs(b.pos[1]) > 4830 and b.pos[2] > 600 and
                direction*a.vel[1] > 100 and direction*b.vel[1] < -90):
            boards[int(direction < 0)].append(b.time)
    for a, b in zip(ball.samples, ball.samples[1:]):
        if not .012 < b.time - a.time < .125 or math.hypot(*b.vel) < 300:
            continue
        impulse = math.hypot(b.vel[0] - a.vel[0], b.vel[1] - a.vel[1],
                             b.vel[2] - a.vel[2] + 650 * (b.time - a.time))
        if impulse < 150:
            continue
        samples = [(c, c.nearest(b.time)) for c in cars if c.times[0] <= b.time <= c.times[-1]]
        close = [(min(math.dist(a.pos, s.pos), math.dist(b.pos, s.pos)), i, c, s)
                 for i, (c, s) in enumerate(samples) if abs(s.time - b.time) < .097]
        if not close:
            continue
        dist, _, attacker, attack = min(close)
        if dist > 193 or (abs(b.pos[0]) > 3985 and impulse > 400) or (
                b.pos[2] < 119 and a.vel[2] < -85 and b.vel[2] > 35 and impulse < 380):
            continue
        defenders = [(c, s) for c, s in samples if c.team != attacker.team]
        if not defenders or any(math.dist(d.pos, b.pos) < 230 for _, d in defenders):
            continue
        touches.append((b, attacker))
        sign = -1 if attacker.team == 0 else 1
        p, v = orient(b, turn=sign < 0).pos, orient(b, turn=sign < 0).vel
        # The observed rebound also catches close-range setups which a
        # straight-line flight estimate would discard.
        hits = boards[attacker.team]
        index = bisect_left(hits, b.time + .04)
        if index < len(hits) and hits[index] - b.time <= 2.8:
            yield "backboard_rebound", b, attacker, -v[1]
        if p[1] > 2300 or p[1] < -4930:
            continue
        if abs(p[0]) > 2750 and p[1] < -2350 and v[0] * p[0] < -250_000 and abs(v[0]) > 360:
            yield "corner_wall_clear", b, attacker, abs(v[0]) + 100
        if v[1] > -280:
            continue
        history = ball.between(b.time - 1.12, b.time - .14)
        roof = airborne_near = 0
        for prev in history:
            c = attacker.nearest(prev.time)
            if abs(c.time - prev.time) > .09:
                continue
            gap = prev.pos[2] - c.pos[2]
            lateral = math.dist(prev.pos[:2], c.pos[:2])
            roof += c.pos[2] < 42 and 85 < gap < 174 and lateral < 103
            airborne_near += c.pos[2] > 100 and prev.pos[2] > 240 and math.dist(prev.pos, c.pos) < 230
        if roof >= 5 and b.pos[2] < 415:
            yield "ground_carry_flick", b, attacker, 40 * roof + max(0, v[2]) * .3
        if attack.pos[2] > 130 and b.pos[2] > 225 and airborne_near >= 4:
            previous_touch = any(c is attacker and .17 <= b.time - older.time <= 1.9
                                 for older, c in touches[-12:])
            if previous_touch or airborne_near >= 7:
                yield "air_dribble", b, attacker, 30 * airborne_near + 150 * previous_touch
        if b.pos[2] < 315 and abs(p[0]) < 3100 and -v[1] > 650 and roof < 4:
            yield "direct_shot", b, attacker, -v[1]


def initiation(attacker, event):
    # Find the last floor-supported sample before the threatening touch. For
    # wall entries this intentionally includes the climb as part of the setup.
    for s in reversed(attacker.between(event.time - 10, event.time)):
        if grounded(s) and abs(s.vel[2]) < 120 and 1 - 2 * (s.quat[0]**2 + s.quat[1]**2) > .90:
            return s
    return None


def scene(ball, attacker, begin, last, lead, minimum=2.5):
    start = begin.time - lead
    ball_samples = ball.between(start, last)
    if len(ball_samples) < 12 or begin.time - ball_samples[0].time < minimum:
        return None
    start, end = ball_samples[0].time, ball_samples[-1].time
    attack = attacker.between(start - .12, end + .12)
    if (not attack or not attack[0].time <= start < end <= attack[-1].time
            or not grounded(attacker.nearest(start))):
        return None
    attack, ball_samples = reconcile(attack, True), reconcile(ball_samples, False)
    if attack and ball_samples:
        turn = attacker.team == 0
        return start, [orient(s, turn) for s in attack], [orient(s, turn) for s in ball_samples]


def placements(attack, ball):
    x, y, _ = attack.pos
    # Square up to the play on the goal side of a deep attacker. In the
    # defensive third start at the far post or on the central small-pad route.
    far = -1 if x >= 0 else 1
    if y > 0:
        bx, by, _ = ball.pos
        positions = [(x*.8, y-1800), (x*.65, y-2200),
                     (bx*.85, min(y,by)-1900), (bx*.70, min(y,by)-2400)]
    else:
        positions = [(far*650, -5000), (far*400, -4650), (0, -4240), (far*1200,-3850), (x*.6,max(-4800,y-1600))]
    for dx, dy in positions:
        if (abs(dy) > 5050 or dy > ball.pos[1]+150 or math.dist((dx,dy),ball.pos[:2])<1800
                or math.dist((dx,dy),attack.pos[:2])<450):
            continue
        yaw = math.atan2(ball.pos[1]-dy, ball.pos[0]-dx)
        yield Sample(0, 0, (dx, dy, 17), (0, 0, 0),
                     (0, 0, math.sin(yaw/2), math.cos(yaw/2)), (0, 0, 0), False, 153)


def save_check(ball, defender, arena, car, deadline, attack, earliest=0):
    # Follow actual recorded positions up to the handoff. Release immediately
    # on a RocketSim car contact, as playback does. Observe another 5 seconds.
    start = ball[0].time
    index = 0
    poses = []
    track = Track(ball)
    opponent = Track(attack)
    for tick in range(math.ceil(120 * (ball[-1].time - start)) + 1):
        t = start + tick/120
        while index+2 < len(ball) and ball[index+1].time < t:
            index += 1
        a, b = ball[index:index+2]
        u = min(1, (t-a.time)/(b.time-a.time))
        pose = replace(a, pos=tuple(x+(y-x)*u for x,y in zip(a.pos,b.pos)),
                       vel=tuple(x+(y-x)*u for x,y in zip(a.vel,b.vel)),
                       angVel=tuple(x+(y-x)*u for x,y in zip(a.angVel,b.angVel)))
        poses.append(sim_state(rs.BallState(), pose))

    profiles = [(24, lead) for lead in (.55, .95, .22, 1.45, 0)]
    profiles.extend((wait, .4) for wait in (80, 140, 210, 285, 360))
    for delay, lookahead in profiles:
        arena.reset_kickoff(0)
        state = sim_state(rs.CarState(), defender)
        state.boost = defender.boost * 100 / 255
        state.is_on_ground = True
        car.set_state(state)
        baseline = arena.orange_score
        blue_score = arena.blue_score
        hit = jump = None
        for tick in range(math.ceil(120*(ball[-1].time-start+deadline+5))):
            t = start + tick/120
            if hit is None and tick < len(poses):
                arena.ball.set_state(poses[tick])
            if tick % 4 == 0:
                state = car.get_state()
                if (hit is None and t < ball[-1].time and
                        math.dist(state.pos.as_tuple(),opponent.nearest(t).pos)<175):
                    break
                live = arena.ball.get_state()
                point = (track.nearest(t+lookahead).pos if t+lookahead < ball[-1].time else
                         tuple(p+lookahead*v for p,v in zip(live.pos.as_tuple(),live.vel.as_tuple())))
                dx, dy = point[0]-state.pos.x, point[1]-state.pos.y
                error = math.remainder(math.atan2(dy, dx)-state.rot_mat.as_angle().yaw, 2*math.pi)
                if tick>=delay and jump is None and state.is_on_ground and live.pos.z > 145 and math.hypot(dx,dy)<450:
                    jump = tick
                controls = rs.CarControls(throttle=1, steer=max(-1,min(1,3*error)),
                                          boost=abs(error)<.45 and math.hypot(dx,dy)>350,
                                          handbrake=abs(error)>1.4,
                                          jump=jump is not None and tick-jump<20)
                car.set_controls(controls if tick>=delay and hit is None else rs.CarControls())
            arena.step(1)
            if arena.orange_score != baseline:
                break
            if hit is None and car.get_state().ball_hit_info.is_valid:
                if tick < delay or (tick+1)/120 < earliest:
                    break
                hit = (tick+1)/120
            if hit is None and tick/120 >= ball[-1].time-start+deadline:
                break
            if arena.blue_score > blue_score:
                if hit is not None:
                    return hit
        else:
            if hit is not None and arena.ball.get_state().pos.y > -3150:
                return hit
    return None


def mine(source, output, all_candidates):
    arena, car_arena = rs.Arena(rs.GameMode.SOCCAR), rs.Arena(rs.GameMode.SOCCAR)
    car = car_arena.add_car(rs.Team.ORANGE)
    results = defaultdict(list)
    funnel = defaultdict(Counter)
    rejected = defaultdict(Counter)
    save_arena = rs.Arena(rs.GameMode.SOCCAR)
    player = save_arena.add_car(rs.Team.BLUE)
    paths = sorted(source.glob("*.replay.json"))
    paths += sorted((BUILD / "ranked-doubles-study").glob("*.replay.json"))
    def duel_first(path):
        meta = path.with_name(path.name.replace(".replay.json", ".json"))
        return json.loads(meta.read_bytes())["playlist_id"] != "ranked-duels"
    paths = sorted({p.name: p for p in reversed(paths)}.values(), key=lambda p: (duel_first(p), p.name))
    # Try scoring finishes across both archives before considering a labeled
    # backboard slot read. All other situations require an unattended goal.
    for path, slot_read in [(p, retry) for retry in (False, True) for p in paths]:
        replay_id = path.name.removesuffix(".replay.json")
        meta = json.loads((path.parent / f"{replay_id}.json").read_bytes())
        if meta["playlist_id"] not in ("ranked-duels", "ranked-doubles"):
            continue
        if not meta.get("min_rank") or not meta.get("max_rank"):
            continue
        ranks = [p.get("rank") for side in ("blue", "orange") for p in meta[side]["players"]]
        if not all(ranks):
            continue
        rank_names = [r["name"].split(" Division")[0] for r in ranks]
        groups = [0 if r["tier"] <= 9 else 1 if r["tier"] <= 15 else 2 for r in ranks]
        # The entire lobby must belong to the chosen rank band.
        if len(set(groups)) != 1:
            continue
        tier = TIERS[groups[0]]
        if not all_candidates and all(results[tier, k] for k in SITUATIONS):
            continue
        if slot_read and results[tier, "backboard_rebound"]:
            continue
        first_time, balls, cars = unpack(json.loads(path.read_bytes()))
        for ball in balls:
            events = sorted(candidate_events(ball, cars), key=lambda e: -e[-1])
            for kind, event, attacker, score in events:
                funnel[tier, kind]["classified"] += 1
                if (not all_candidates and results[tier, kind]) or (slot_read and kind != "backboard_rebound"):
                    continue
                begin = initiation(attacker, event)
                if not begin:
                    continue
                turn = attacker.team == 0
                last = event.time + .075
                if kind == "backboard_rebound":
                    history = ball.between(event.time, event.time + 2.8)
                    board = next((b for a,b in zip(history, history[1:])
                                  if orient(a,turn).vel[1] < -100 and orient(b,turn).vel[1] > 90
                                  and orient(b,turn).pos[1] < -4830 and b.pos[2] > 600), None)
                    if not board:
                        continue
                    last = board.time + .08
                # A center or rebound can need a second attacking touch to score.
                # Keep that finish on the same replay track. Reject third-car involvement.
                ends = [last]
                if not slot_read and kind in ("corner_wall_clear", "backboard_rebound", "air_dribble"):
                    ends.extend(s.time+.065 for s in ball.between(last+.1, last+3.2)
                                if math.dist(s.pos, attacker.nearest(s.time).pos)<195)
                for end in ends:
                    raw = ball.between(last-.14, end)
                    if not raw:
                        continue
                    terminal = orient(raw[-1],turn)
                    if (slot_time(terminal,arena) is None if slot_read else not reaches_goal(terminal,arena)):
                        continue
                    clip = next((clip for lead in (2.65,3,3.5,4,4.5,5,6) if
                                 (clip := scene(ball, attacker, begin, end, lead))), None)
                    if not clip:
                        continue
                    start, attack, ball_samples = clip
                    if any(math.dist(c.nearest(s.time).pos,s.pos)<215
                           for s in ball.between(start,end) for c in cars if c is not attacker
                           and c.times[0]<=s.time<=c.times[-1]):
                        continue
                    # Use the same clock and rounded quaternions as the JSON consumer.

                    ball_samples = [replace(parsed_sample(s.output(start)),frame=s.frame)
                                    for s in ball_samples]
                    attack = [replace(parsed_sample(s.output(start)),frame=s.frame) for s in attack]
                    checks = {}
                    for mirror, side in ((False,"ordinary"),(True,"mirrored")):
                        ac = [orient(s,mirror=mirror) for s in attack]
                        ba = [orient(s,mirror=mirror) for s in ball_samples]
                        goal, _ = past_net(ba[-1],arena)
                        slot = slot_time(ba[-1],arena) if slot_read else None
                        if (slot_read and (slot is None or goal)) or (not slot_read and (not goal or goal < .20)):
                            break
                        ca = local_checks(ac,car_arena,car,rejected[tier,kind,"car"])
                        bc = local_checks(ba,arena,rejected=rejected[tier,kind,"ball"])
                        if not ca or not bc:
                            break
                        checks[side] = dict(attacker=ca,ball=bc,unattended_goal_s=goal,slot_s=slot)
                    if len(checks) != 2:
                        continue
                    earliest = board.time-start if slot_read else 0
                    for defense in placements(attack[0],ball_samples[0]):
                        for mirror, side in ((False,"ordinary"),(True,"mirrored")):
                            saved = save_check([orient(s,mirror=mirror) for s in ball_samples],
                                               orient(defense,mirror=mirror),save_arena,player,
                                               checks[side]["unattended_goal_s"] or 2.5,
                                               [orient(s,mirror=mirror) for s in attack], earliest)
                            if saved is None:
                                break
                            checks[side]["save_s"] = saved
                        else:
                            break
                    else:
                        continue
                    break
                else:
                    continue
                record = dict(
                    objective="clear_slot_rebound" if slot_read else "prevent_goal",
                    id=f"{tier.lower()}-{kind.replace('_', '-')}", tier=tier, situation=kind,
                    source=dict(replay_id=replay_id, playlist=meta["playlist_id"],
                                lobby_ranks=rank_names, attacker_team=attacker.team,
                                start_frame=ball_samples[0].frame, event_frame=event.frame,
                                start_s=round(start - first_time, 6),
                                event_s=round(event.time - first_time, 6)),
                    duration=ball_samples[-1].time,
                    event_time=round(event.time - start, 6),
                    initiation_time=round(begin.time-start,6), initiation_frame=begin.frame,
                    board_time=round(board.time-start,6) if kind=="backboard_rebound" else None,
                    defender_start=dict(defense.output(defense.time), boost=round(defense.boost * 100 / 255, 3)),
                    attacker=[s.output(0) for s in attack],
                    ball=[s.output(0) for s in ball_samples],
                    checks=checks,
                )
                # A corner feed may end with a direct shot. Keep the full build-up
                # and find another direct shot instead of shipping that finish twice.
                overlap = []
                for other in SITUATIONS:
                    for item in results[tier, other]:
                        prior = item[1]
                        origin = prior["source"]
                        if (origin["replay_id"] == replay_id and
                                max(origin["start_s"], record["source"]["start_s"]) <
                                min(origin["start_s"] + prior["duration"],
                                    record["source"]["start_s"] + record["duration"])):
                            overlap.append((other, item))
                if any(other != "direct_shot" or kind == "direct_shot" for other, _ in overlap):
                    continue
                for other, item in overlap:
                    results[tier, other].remove(item)
                results[tier, kind].append((score, record))
        print(replay_id, tier, {kind: len(results[tier, kind]) for kind in SITUATIONS}, flush=True)
    for key, counts in sorted(funnel.items()):
        print(key, dict(counts))
    for key, counts in sorted(rejected.items()):
        print(key, dict(counts))
    if all_candidates:
        all_candidates.write_text(json.dumps({f"{t}/{k}": sorted(v, key=lambda p: -p[0])
                                              for (t, k), v in results.items()}), encoding="utf-8")
    missing = [(tier, kind) for tier in TIERS for kind in SITUATIONS if not results[tier, kind]]
    if missing:
        raise SystemExit(f"Unfilled cells: {missing}")
    scenes, used = [], set()
    for tier in TIERS:
        for kind in SITUATIONS:
            ranked = sorted(results[tier, kind], key=lambda row: -row[0])
            # Prefer a different replay for every situation, where the archive offers one.
            _, selected = next((r for r in ranked if r[1]["source"]["replay_id"] not in used), ranked[0])
            used.add(selected["source"]["replay_id"])
            scenes.append(selected)
    top = dict(schema_version=2, simulation="RocketSim 2.2.1, Soccar, Octane, 120 Hz",
               quat_order="xyzw", units="uu, uu/s, radians/s, seconds", defending_goal_y=-5120,
               scenarios=scenes)
    output.write_text(json.dumps(top, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(f"{len(scenes)} selected scenarios, {len(used)} distinct ranked replays")


def parsed_sample(row, boost=-1):
    return Sample(0, row["time"], tuple(row["pos"]), tuple(row["vel"]),
                  unit(row["quat"]), tuple(row["angVel"]), row["boosting"], boost)


def check_dataset(path):
    """Recheck the emitted samples, independently of the raw replay archive."""
    data = json.loads(path.read_bytes())
    rows = data["scenarios"]
    assert data["quat_order"] == "xyzw" and data["defending_goal_y"] == -5120
    assert [(s["tier"], s["situation"]) for s in rows] == [
        (tier, kind) for tier in TIERS for kind in SITUATIONS]
    arena, car_arena = rs.Arena(rs.GameMode.SOCCAR), rs.Arena(rs.GameMode.SOCCAR)
    car = car_arena.add_car(rs.Team.ORANGE)
    save_arena = rs.Arena(rs.GameMode.SOCCAR)
    player = save_arena.add_car(rs.Team.BLUE)
    count = 0
    for row in rows:
        assert row["source"]["playlist"] in ("ranked-duels","ranked-doubles")
        assert 2.5 <= row["initiation_time"] <= row["event_time"]
        assert row["source"]["start_frame"] < row["initiation_frame"] <= row["source"]["event_frame"]
        assert math.isclose(row["ball"][-1]["time"], row["duration"], abs_tol=1e-6)
        assert row["ball"][0]["time"] == 0
        assert row["attacker"][0]["time"] <= 0 < row["duration"] <= row["attacker"][-1]["time"]
        defender = parsed_sample(row["defender_start"], row["defender_start"]["boost"] * 255 / 100)
        assert grounded(defender) and 0 <= defender.boost <= 255
        authored = Track([parsed_sample(s) for s in row["attacker"]])
        setup = authored.nearest(row["initiation_time"])
        assert setup.time == row["initiation_time"] and grounded(setup) and abs(setup.vel[2]) < 120
        ball_start = parsed_sample(row["ball"][0])
        attack_start = authored.nearest(0)
        assert grounded(attack_start) and math.dist(defender.pos[:2],ball_start.pos[:2]) >= 1800
        assert defender.pos[1] <= ball_start.pos[1]+150
        if attack_start.pos[1] > 500:
            assert math.dist(defender.pos,attack_start.pos) < 3800
        if row["situation"] == "backboard_rebound":
            samples = [parsed_sample(s) for s in row["ball"]]
            index = next(i for i,s in enumerate(samples) if s.time == row["board_time"])
            assert index and samples[index-1].vel[1] < -100 and samples[index].vel[1] > 90
            assert samples[index].pos[1] < -4800 and samples[index].pos[2] > 570
        for side, mirror in (("ordinary", False), ("mirrored", True)):
            attack = [orient(parsed_sample(s), mirror=mirror) for s in row["attacker"]]
            ball = [orient(parsed_sample(s), mirror=mirror) for s in row["ball"]]
            assert local_checks(attack, car_arena, car), (row["id"], side, "attacker")
            assert local_checks(ball, arena), (row["id"], side, "ball")
            goal, _ = past_net(ball[-1], arena)
            expected = row["checks"][side]
            if row["objective"] == "clear_slot_rebound":
                assert row["situation"] == "backboard_rebound" and goal is None
                assert slot_time(ball[-1],arena) == expected["slot_s"] and expected["slot_s"] is not None
            else:
                assert goal and goal == expected["unattended_goal_s"], (row["id"], side, "goal", goal)
            saved = save_check(ball, orient(defender,mirror=mirror),save_arena,player,goal or 2.5,attack,
                               row["board_time"] if row["objective"] == "clear_slot_rebound" else 0)
            assert saved is not None and abs(saved-expected["save_s"]) <= 1/120, (row["id"],side,"save",saved)
            print(row["id"],side,"lead",row["initiation_time"],"goal",goal,"save",saved)
            count += 1
    print(f"{len(rows)} ranked clips, {count} orientation checks passed")


def emit_catalog():
    """Use the project's defense-only emitter, then label any slot-read exceptions."""
    import generate_track_b_headers as emitter
    emitter.emit_defense()
    header = emitter.OUT_DEFENSE.read_text(encoding="utf-8")
    rows = json.loads(emitter.JSON_PATH.read_bytes())["scenarios"]
    for row in rows:
        if row["objective"] == "clear_slot_rebound":
            prefix = f'"{row["id"]}", '
            header = header.replace(prefix + '"Backboard Rebound Read"',
                                    prefix + '"Backboard Rebound / Slot Clear"')
    emitter.OUT_DEFENSE.write_text(header, encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=BUILD / "defense-replays")
    parser.add_argument("--output", type=Path, default=PROJECT / "research/defense_15_tracks.json")
    parser.add_argument("--all-candidates", type=Path)
    parser.add_argument("--check", type=Path, help="verify an exported dataset")
    args = parser.parse_args()
    rs.init(str(MESHES))
    if args.check:
        check_dataset(args.check)
    else:
        mine(args.source, args.output, args.all_candidates)
        check_dataset(args.output)
        if args.output.resolve() == PROJECT / "research/defense_15_tracks.json":
            emit_catalog()
