"""Screen authored attack starts on both sides in RocketSim 2.2.1.

Run with 64-bit CPython 3.11: python -B AscendTraining/tests/screen_shot_variation.py
The bounds are a discrete screen. Keep the box centered on the authored start.
Use the same signed lateral and yaw offset pair tested here (local car-right
and positive yaw, reflected together on a mirrored launch). Never extrapolate.
"""
import argparse
from collections import Counter
import csv
from dataclasses import dataclass
from itertools import product
import math
from pathlib import Path
import sys

PROJECT = Path(__file__).resolve().parents[1]
BUILD = PROJECT.parent / "build"
sys.path.insert(0, str(BUILD / "simlib"))
import RocketSim as rs

MESHES = BUILD / "rlgym/rlgym/rocket_league/sim/collision_meshes"
CATALOGS = (
    ("Striker", "AscendTraining-packs-066.txt", ("Beginner", "Intermediate", "Advanced")),
    ("Double Taps", "DoubleTapShots.txt", ("Beginner", "Intermediate", "Advanced")),
    ("Aerial Shots", "AerialShots.txt", ("Intermediate", "Advanced")),
)
STEP = 4
HZ = 120
HORIZON = 540


@dataclass(frozen=True)
class Shot:
    exercise: str
    tier: str
    slot: int
    pack: str
    source_round: int
    car: tuple
    car_angle: tuple
    ball: tuple
    feed: tuple
    car_speed: float


def load_catalogs():
    radians = math.tau / 65536
    for exercise, name, tiers in CATALOGS:
        tokens = iter((PROJECT / "assets" / name).read_text(encoding="utf-8-sig").split())
        for tier in tiers:
            count = int(next(tokens))
            for slot in range(1, count + 1):
                values = [float(next(tokens)) for _ in range(12)]
                code, source_round = next(tokens), int(next(tokens))
                speed = 0 if exercise == "Striker" else float(next(tokens))
                x, y, z, pitch, yaw, roll, bx, by, bz, bp, ba, bs = values
                if exercise != "Double Taps" and z < 55 and not pitch and not roll:
                    flat_field = abs(x) < 3850 and abs(y) < 4900
                    inside_goal = exercise == "Aerial Shots" and abs(x) < 750 and abs(y) < 5600
                    if flat_field or inside_goal:
                        z = 17
                yield Shot(exercise, tier, slot, code, source_round, (x, y, z),
                           (yaw * radians, pitch * radians, roll * radians), (bx, by, bz),
                           (ba * radians, bp * radians, bs), speed)
        if next(tokens, None) is not None:
            raise ValueError(f"Trailing data in {name}")


def clamp(value, lo=-1, hi=1):
    return max(lo, min(hi, value))


def ball_state(shot, sign, speed_pct, angle_deg):
    yaw, pitch, speed = shot.feed
    yaw += math.radians(angle_deg)
    speed *= 1 + speed_pct / 100
    horizontal = speed * math.cos(pitch)
    x, y, z = shot.ball
    return rs.BallState(pos=rs.Vec(sign * x, y, z),
                        vel=rs.Vec(sign * horizontal * math.cos(yaw),
                                   horizontal * math.sin(yaw), speed * math.sin(pitch)))


def car_state(shot, sign, offset, yaw_deg, boost):
    yaw, pitch, roll = shot.car_angle
    x, y, z = shot.car
    x -= math.sin(yaw) * offset
    y += math.cos(yaw) * offset
    yaw += math.radians(yaw_deg)
    if sign == -1:
        yaw, roll = math.pi - yaw, -roll
    state = rs.CarState()
    state.pos = rs.Vec(sign * x, y, z)
    state.vel = rs.Vec(shot.car_speed * math.cos(yaw), shot.car_speed * math.sin(yaw), 0)
    state.rot_mat = rs.Angle(yaw, pitch, roll).as_rot_mat()
    state.is_on_ground = z <= 30 and abs(pitch) < .04 and abs(roll) < .04
    state.boost = boost
    return state


def recommend_boost(shot):
    """Conservative one-run starting budget in boost units, factoring goal distance and full pads."""
    big_pads = ((-3072, -4096), (3072, -4096), (-3072, 4096), (3072, 4096), (-3584, 0), (3584, 0))
    d_pad = min(math.dist(shot.car[:2], p) for p in big_pads)
    d_goal = math.hypot(shot.car[0], 5120 - shot.car[1])
    if d_pad <= 550 and (shot.exercise != "Striker" or d_goal >= 6800):
        return 100
    distance = math.dist(shot.car[:2], shot.ball[:2])
    height = max(0, shot.ball[2] - 125)
    speed = shot.feed[2]
    allowance = {"Striker": 15, "Double Taps": 42, "Aerial Shots": 33}[shot.exercise]
    # Boost burns about 33 per second. Estimate extra approach, cross-map distance, and climb time.
    goal_allowance = max(0.0, (d_goal - 2500.0) / 145.0) if shot.exercise != "Striker" else max(0.0, (d_goal - 2500.0) / 190.0)
    suggested = max(allowance + distance / 125 + height / 25 + speed / 360, allowance + goal_allowance)
    return int(max(15, min(100, round(suggested / 5) * 5)))


def surface_sample(a, b):
    """Identify changes of direction on curved walls separately from flat banks."""
    if b.pos.y > 4920 and b.pos.z > 580 and a.vel.y > 100 and b.vel.y < -90:
        return "backboard"
    side = abs(b.pos.x) > 3750
    end = abs(b.pos.y) > 4650
    corner = abs(b.pos.x) > 3100 and abs(b.pos.y) > 3900
    if corner and math.hypot(a.vel.x - b.vel.x, a.vel.y - b.vel.y) > 260:
        return "corner_seam"
    if side and b.pos.z < 260 and b.vel.z - a.vel.z > 110:
        return "sidewall_curve"
    if side and a.vel.x * b.vel.x < -13_000:
        return "sidewall"
    if end and abs(b.pos.x) > 890 and a.vel.y * b.vel.y < -13_000:
        return "end_wall"
    return None


class Screen:
    def __init__(self):
        self.free = rs.Arena(rs.GameMode.SOCCAR)
        self.arena = rs.Arena(rs.GameMode.SOCCAR)
        self.car = self.arena.add_car(rs.Team.BLUE)

    def path(self, start):
        self.free.reset_kickoff(0)
        self.free.ball.set_state(start)
        score = self.free.blue_score + self.free.orange_score
        previous = self.free.ball.get_state()
        path, events = [previous], []
        goal = None
        # A supplied board feed can need more lead-in than a direct shot.
        for tick in range(STEP, HORIZON + 17, STEP):
            self.free.step(STEP)
            current = self.free.ball.get_state()
            kind = surface_sample(previous, current)
            if kind and (not events or events[-1][0] != kind or tick - events[-1][1] > 16):
                events.append((kind, tick, current.pos.z, abs(current.pos.x)))
            if self.free.blue_score + self.free.orange_score != score:
                goal = goal or tick
            path.append(current)
            previous = current
        return path, events, goal

    def follow_up(self, ball, car, lead, takeoff):
        """Continue the same car after its first hit and require an airborne board follow-up."""
        path, walls, goal = self.path(ball)
        board = next((e for e in walls if e[0] == "backboard" and e[1] < 315), None)
        if board is None or (goal and goal <= board[1]):
            return False
        hit_tick = car.ball_hit_info.tick_count_when_hit
        jump = -120
        for tick in range(0, min(board[1] + 215, HORIZON), STEP):
            c = self.car.get_state()
            b = self.arena.ball.get_state()
            if c.ball_hit_info.is_valid and c.ball_hit_info.tick_count_when_hit != hit_tick:
                return tick >= board[1] - STEP and not c.is_on_ground and b.pos.z > 195
            q, p = c.pos, b.pos
            horizon = clamp(math.hypot(p.x - q.x, p.y - q.y) / 1900, .08, lead)
            target_tick = max(board[1] + 8, tick + round(horizon * HZ))
            target = path[min(len(path) - 1, target_tick // STEP)].pos
            dx, dy = target.x - q.x, target.y - q.y
            distance = math.hypot(dx, dy)
            a = c.rot_mat.as_angle()
            error = math.remainder(math.atan2(dy, dx) - a.yaw, math.tau)
            pitch = math.atan2(target.z - q.z - 35, max(60, distance))
            if (c.is_on_ground and tick - jump > 82 and abs(error) < .65
                    and distance < clamp(takeoff * target.z, 205, 1000)):
                jump = tick
            age = tick - jump
            u = rs.CarControls(throttle=1, steer=clamp(3.3 * error),
                               yaw=clamp(3 * error - .28 * c.ang_vel.z),
                               pitch=clamp(3.1 * (a.pitch - pitch)), roll=clamp(-2.2 * a.roll),
                               jump=0 <= age < 18 or age == 28,
                               boost=abs(error) < .5 and (distance > 280 if c.is_on_ground
                                       else abs(a.pitch - pitch) < .50))
            if age == 28:
                u.yaw = u.roll = u.pitch = 0
            self.car.set_controls(u)
            self.arena.step(STEP)
        return False

    def contact(self, shot, ball, start, path):
        contacts = []
        # Each row uses the same small portfolio of boost thresholds and jump timing.
        for lead, takeoff in ((.43, 1.45), (.68, 1.80), (.29, 1.18)):
            self.arena.reset_kickoff(0)
            self.arena.ball.set_state(ball)
            self.car.set_state(start)
            jump = -120
            floor_only = shot.exercise == "Striker"
            for tick in range(0, HORIZON, STEP):
                c = self.car.get_state()
                b = self.arena.ball.get_state()
                if c.ball_hit_info.is_valid:
                    if (shot.exercise != "Double Taps"
                            or self.follow_up(b, c, lead, takeoff)):
                        contacts.append((tick, b.pos.z, b.vel.y, c.is_on_ground))
                    break
                p, q = b.pos, c.pos
                distance = math.hypot(p.x - q.x, p.y - q.y)
                prediction = max(.04, min(lead, distance / 1850))
                target = path[min(len(path) - 1, (tick + round(prediction * HZ)) // STEP)].pos
                dx, dy = target.x - q.x, target.y - q.y
                horizontal = math.hypot(dx, dy)
                angles = c.rot_mat.as_angle()
                error = math.remainder(math.atan2(dy, dx) - angles.yaw, math.tau)
                elevation = math.atan2(target.z - q.z - 25, max(60, horizontal))
                if tick - jump > 82 and c.is_on_ground and abs(error) < .72:
                    if target.z > (155 if floor_only else 134) and horizontal < clamp(
                            takeoff * target.z, 205, 1000):
                        jump = tick
                age = tick - jump
                air_boost = abs(angles.pitch - elevation) < .51 and (horizontal > 75 or target.z > q.z + 90)
                controls = rs.CarControls(
                    throttle=1, steer=clamp(3.3 * error),
                    yaw=clamp(3 * error - .28 * c.ang_vel.z),
                    pitch=clamp(3.1 * (angles.pitch - elevation)),
                    roll=clamp(-2.2 * angles.roll), jump=0 <= age < 18 or age == 28,
                    boost=abs(error) < .52 and (horizontal > 450 if c.is_on_ground else air_boost),
                    handbrake=c.is_on_ground and abs(error) > 1.15,
                )
                if age == 28:
                    controls.yaw = controls.roll = controls.pitch = 0
                self.car.set_controls(controls)
                self.arena.step(STEP)
        return contacts

    def board_contact(self, sign, ball, start, board_tick):
        """Track a supplied rebound with a separate set of approach and jump timings."""
        contacts = []
        for offset, lead, near, lift, delay in (
                (0, .45, 560, 2.2, 0), (-300, .36, 750, 1.8, 0),
                (285, .48, 660, 2.5, 26), (0, .28, 640, 1.7, 60),
                (-125, .55, 800, 2.8, 40), (170, .30, 480, 1.7, 12)):
            self.arena.reset_kickoff(0)
            self.arena.ball.set_state(ball)
            self.car.set_state(start)
            jump = -120
            for tick in range(0, HORIZON, STEP):
                c = self.car.get_state()
                b = self.arena.ball.get_state()
                if c.ball_hit_info.is_valid:
                    if tick >= board_tick and not c.is_on_ground and b.pos.z > 150:
                        contacts.append((tick, b.pos.z, b.vel.y, c.is_on_ground))
                    break
                p, q, v = b.pos, c.pos, b.vel
                tau = clamp(math.dist(p.as_tuple(), q.as_tuple()) / 2150, .025, lead)
                x, y, z = p.x + v.x * tau, p.y + v.y * tau, max(95, p.z + v.z * tau - 325 * tau**2)
                if y > 5025:
                    y = 5025 - (y - 5025) * .6
                dx, dy, dz = sign * offset - x, 5120 - y, 220 - z
                length = max(1, math.hypot(dx, dy, dz))
                dx, dy, dz = x - dx * 95 / length - q.x, y - dy * 95 / length - q.y, z - dz * 95 / length - q.z
                distance = math.hypot(dx, dy)
                a = c.rot_mat.as_angle()
                error = math.remainder(math.atan2(dy, dx) - a.yaw, math.tau)
                pitch = math.atan2(dz, max(1, distance))
                if c.is_on_ground and tick - jump > 60 and abs(error) < .78:
                    if z > 145 and distance < max(near, z * lift):
                        jump = tick
                age = tick - jump
                u = rs.CarControls(throttle=1, steer=clamp(3 * error),
                                   yaw=clamp(2.8 * error - .35 * c.ang_vel.z),
                                   pitch=clamp(3 * (a.pitch - pitch)), roll=clamp(-2 * a.roll),
                                   boost=tick >= delay and abs(error) < .60
                                   and (c.is_on_ground or abs(a.pitch - pitch) < .65),
                                   jump=0 <= age < 20 or age == 28)
                if age == 28:
                    u.pitch = u.yaw = 0
                self.car.set_controls(u)
                self.arena.step(STEP)
        return contacts

    def check(self, shot, sign, variation, budget, expected=None):
        speed, angle, offset, yaw = variation
        ball = ball_state(shot, sign, speed, angle)
        start = car_state(shot, sign, offset, yaw, budget)
        path, events, goal = self.path(ball)
        board = next((e for e in events if e[0] == "backboard" and e[1] < 400), None)
        if goal:
            return "unattended_goal", None
        needs_board = shot.exercise == "Double Taps" and bool(board)
        if expected is not None and needs_board != expected[0]:
            return "changed_backboard_feed", None
        hits = (self.board_contact(sign, ball, start, board[1]) if needs_board
                else self.contact(shot, ball, start, path))
        if shot.exercise == "Striker":
            hits = [h for h in hits if h[2] > 100]
        elif shot.exercise == "Aerial Shots":
            # A low first touch can be the authored pop. Preserve its height band.
            hits = [h for h in hits if h[1] > 145 or h[2] > 180]
        if not hits:
            return ("double_tap_follow_up_unverified" if shot.exercise == "Double Taps"
                    and not needs_board else "intercept_unverified"), None
        earliest = min(hits)
        if expected is not None:
            earliest = min(hits, key=lambda h: abs(h[0] - expected[1]) + abs(h[1] - expected[2]) / 10)
            if abs(earliest[0] - expected[1]) > 52 or abs(earliest[1] - expected[2]) > 215:
                return "changed_contact_window", None
        relevant = [e for e in events if e[1] <= earliest[0] + 8]
        if any(e[0] == "corner_seam" for e in relevant):
            return "corner_seam_dependency", None
        if expected is not None:
            prior_events = expected[3]
            if len(prior_events) != len(relevant) or any(
                    old[0] != new[0] or abs(old[1] - new[1]) > 24 or
                    abs(old[2] - new[2]) > 190 or abs(old[3] - new[3]) > 320
                    for old, new in zip(prior_events, relevant)):
                return "changed_wall_bounce", None
        return "passed", (needs_board, earliest[0], earliest[1], relevant)


def cases(speed, angle, offset, yaw):
    for s, a, c in product((-1, 0, 1) if speed else (0,),
                            (-1, 0, 1) if angle else (0,), (-1, 0, 1)):
        if s or a or c:
            yield (s * speed, a * angle, c * offset, c * yaw)


def screen(sim, shot):
    budget = recommend_boost(shot)
    baselines = {}
    failures = Counter()
    attempts = passed = 0
    for side in (1, -1):
        reason, result = sim.check(shot, side, (0, 0, 0, 0), budget)
        attempts += 1
        if result is None:
            failures[f"baseline_{reason}"] += 1
        else:
            passed += 1
            baselines[side] = result
    bounds = (0, 0, 0, 0)
    if len(baselines) < 2:
        # Still expose both sides to mild perturbations for diagnostic coverage.
        # A successful perturbed attempt cannot certify a failed authored baseline.
        for side, direction in product((1, -1), (1, -1)):
            variation = (direction * 3, direction * 1.5, direction * 22.5, direction)
            if shot.feed[2] == 0:
                variation = (0, 0, *variation[2:])
            reason, result = sim.check(shot, side, variation, budget, baselines.get(side))
            attempts += 1
            passed += result is not None
            if result is None:
                failures[reason] += 1
    else:
        for trial in ((6, 3, 45, 2), (3, 1.5, 22.5, 1)):
            envelope = trial if shot.feed[2] else (0, 0, *trial[2:])
            rejected = False
            for case, side in product(cases(*envelope), (1, -1)):
                reason, result = sim.check(shot, side, case, budget, baselines[side])
                attempts += 1
                passed += result is not None
                if result is None:
                    failures[reason] += 1
                    rejected = True
            if not rejected:
                bounds = envelope
                break
    return dict(exercise=shot.exercise, tier=shot.tier, slot=shot.slot, pack_code=shot.pack,
                source_round=shot.source_round, variation_allowed=int(any(bounds)),
                speed_pct=bounds[0], angle_deg=bounds[1], car_offset=bounds[2], car_yaw_deg=bounds[3],
                realistic_boost=budget, simulations=attempts, simulations_passed=passed,
                double_tap_feed=(("supplied" if baselines[1][0] else "player-created")
                                 if shot.exercise == "Double Taps" and 1 in baselines else ""),
                baseline_ordinary_contact_s=round(baselines[1][1] / HZ, 3) if 1 in baselines else "",
                baseline_mirrored_contact_s=round(baselines[-1][1] / HZ, 3) if -1 in baselines else "",
                failures=" ".join(f"{name}={count}" for name, count in sorted(failures.items())))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=PROJECT / "research/VARIATION_SCREENING.csv")
    args = parser.parse_args()
    rs.init(str(MESHES))
    sim = Screen()
    counts = Counter()
    with args.output.open("w", encoding="utf-8", newline="") as out:
        writer = None
        for shot in load_catalogs():
            row = screen(sim, shot)
            if writer is None:
                writer = csv.DictWriter(out, fieldnames=row.keys())
                writer.writeheader()
            writer.writerow(row)
            counts[shot.exercise, row["variation_allowed"]] += 1
            if sum(counts.values()) % 20 == 0:
                print(sum(counts.values()), dict(counts), flush=True)
    print(dict(counts))


if __name__ == "__main__":
    main()
