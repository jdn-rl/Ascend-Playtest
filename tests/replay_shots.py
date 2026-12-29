"""Replay the packaged scoring inputs on a standard, open Soccar goal.

Requires RocketSim 2.2.1. Pass the installed packs-066 text file and a
RocketSim collision_meshes directory containing the soccar subdirectory.
"""
import argparse
import csv
import gzip
import json
import math
import struct
from pathlib import Path

import RocketSim as rs


def single(value):
    return struct.unpack("f", struct.pack("f", value))[0]


def installed_rounds(path):
    lines = iter(path.read_text().splitlines())
    for tier in range(3):
        for _ in range(int(next(lines))):
            *values, code, source_round = next(lines).split()
            cx, cy, cz, cp, yaw, roll, x, y, z, pitch, bearing, speed = map(float, values)
            unit = single(math.tau / 65536)
            pitch = single(pitch * unit)
            bearing = single(bearing * unit)
            horizontal = single(speed * single(math.cos(pitch)))
            velocity = rs.Vec(horizontal * single(math.cos(bearing)),
                              horizontal * single(math.sin(bearing)), speed * single(math.sin(pitch)))
            rotation = rs.Angle(yaw * math.tau / 65536, cp * math.tau / 65536, roll * math.tau / 65536)
            car = rs.CarState(pos=rs.Vec(cx, cy, cz), rot_mat=rotation.as_rot_mat(), boost=100)
            ball = rs.BallState(pos=rs.Vec(x, y, z), vel=velocity)
            yield f"{tier}/{code}/{source_round}", tier, car, ball
    if next(lines, None) is not None:
        raise ValueError("Unexpected trailing catalog data")


def rolls_toward_car(car, ball):
    dx = car.pos.x - ball.pos.x
    dy = car.pos.y - ball.pos.y
    speed = math.hypot(ball.vel.x, ball.vel.y)
    if speed <= 100 or ball.vel.x * dx + ball.vel.y * dy <= .55 * speed * math.hypot(dx, dy):
        return False

    arena = rs.Arena(rs.GameMode.SOCCAR)
    arena.ball.set_state(ball)
    for _ in range(24):
        if arena.ball.get_state().pos.z >= 155:
            return False
        arena.step(6)
    return arena.ball.get_state().pos.z < 155


def scores(tier, car_start, ball_start, controls, *, mode):
    arena = rs.Arena(rs.GameMode.SOCCAR)
    car = arena.add_car(rs.Team.BLUE)
    car.set_state(car_start)
    arena.ball.set_state(ball_start)
    saw_backboard = False
    reached_backboard = False
    for tick in controls:
        throttle, steer, boost, jump, *dodge = tick
        pitch, yaw = dodge if dodge else (0, 0)
        before = arena.ball.get_state()
        incoming = before.vel
        car.set_controls(rs.CarControls(throttle=throttle, steer=steer, boost=boost, jump=jump,
                                        pitch=pitch, yaw=yaw))
        arena.step(6)
        ball = arena.ball.get_state()
        reached_backboard |= ball.pos.y > 5000 and ball.pos.z > 650
        saw_backboard |= before.pos.y > 4980 and before.pos.z > 600 and incoming.y > 0 and ball.vel.y < 0
        if ball.last_hit_car_id != car.id:
            continue
        state = car.get_state()
        if mode == "backboard" and (not saw_backboard or not state.has_flipped
                                    or ball.pos.z > 390 or state.pos.z > 240):
            return False
        if mode == "aerial" and (reached_backboard or state.is_on_ground
                                 or before.pos.z < 115 or (tier == 0 and before.pos.z > 450)):
            return False
        if mode == "redirect" and (reached_backboard or state.is_on_ground or state.has_flipped
                                   or before.pos.z < 475 or math.hypot(*incoming.as_tuple()) < 1200
                                   or ball.vel.z >= -120 or incoming.z - ball.vel.z < 25):
            return False
        if mode == "power" and tier < 2 and (jump or not state.is_on_ground or ball.pos.z > (165, 160)[tier]):
            return False
        if mode == "power" and tier == 1:
            horizontal = math.hypot(incoming.x, incoming.y)
            target = math.atan2(5120 - ball.pos.y, -ball.pos.x)
            angle = math.remainder(math.atan2(incoming.y, incoming.x) - target, math.tau)
            if abs(incoming.z) > 490 or horizontal > 1100 and (ball.pos.z > 135 or abs(angle) < math.radians(105)):
                return False
        if mode == "low finish" and (before.pos.z > 270 or state.pos.z > 155 or abs(incoming.z) > 825):
            return False
        # Continue the struck ball alone so a later touch cannot earn the pass.
        flight = rs.Arena(rs.GameMode.SOCCAR)
        flight.ball.set_state(ball)
        for _ in range(120):
            flight.step(6)
            pos = flight.ball.get_state().pos
            if pos.y > 5220 and abs(pos.x) < 890 and pos.z < 635:
                return True
        return False
    return False


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("meshes", type=Path)
    args = parser.parse_args()
    rs.init(str(args.meshes))
    fixture = Path(__file__).with_name("scoring-inputs.json.gz")
    with gzip.open(fixture, "rt") as stream:
        inputs = json.load(stream)
    tiers = ("Beginner", "Intermediate", "Advanced")
    report = Path(__file__).resolve().parents[1] / "research" / "SHOT_CHECKS.csv"
    with report.open() as stream:
        modes = {
            f"{tiers.index(row['difficulty'])}/{row['pack']}/{row['source_round']}": row["validation"]
            for row in csv.DictReader(stream)
        }
    passed = [0, 0, 0]
    layout_only = [0, 0, 0]
    player_examples = {
        "1/C7E0-9E0B-B739-A899/1",
        "2/C7E0-9E0B-B739-A899/1",
        "2/C7E0-9E0B-B739-A899/10",
    }
    for key, tier, car, ball in installed_rounds(args.catalog):
        mode = modes.pop(key)
        if tier > 0 and rolls_toward_car(car, ball):
            raise SystemExit(f"Ground roll toward the player in {key}")
        if key in player_examples and key not in inputs:
            if math.hypot(*ball.vel.as_tuple()) < 1000 or ball.pos.y >= 4800:
                raise SystemExit(f"Unexpected launch state for {key}")
            layout_only[tier] += 1
            continue
        controls = inputs.pop(key)
        if mode == "downward redirect":
            mode = "redirect"
        if mode == "redirect":
            forward = car.rot_mat.forward
            goal_bearing = math.atan2(5120 - car.pos.y, -car.pos.x)
            heading = math.atan2(forward.y, forward.x)
            if abs(math.remainder(heading - goal_bearing, math.tau)) > math.radians(45):
                raise SystemExit(f"Redirect starts with the goal outside the expected forward view: {key}")
        if mode not in {"power", "low finish", "backboard", "aerial", "redirect"}:
            raise SystemExit(f"Unknown validation mode {mode} for {key}")
        if not scores(tier, car, ball, controls, mode=mode):
            raise SystemExit(f"Failed scoring run {key}")
        passed[tier] += 1
    if inputs or modes or [scores + layouts for scores, layouts in zip(passed, layout_only)] != [30, 56, 56]:
        raise SystemExit("Catalog and scoring input coverage differ")
    print(f"Verified scoring runs: {passed}. Player-selected layouts: {layout_only}.")
