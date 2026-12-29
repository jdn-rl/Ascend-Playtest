"""Check the native Immortal engine against upstream Python and RocketSim 2.2.1.

Run with the workspace Python 3.11 and NumPy. Builds use a temporary directory.
--parity-only runs the C++ reference checks and benchmark without RocketSim.
"""

import argparse
import ast
from collections import defaultdict
import ctypes as ct
from importlib.metadata import version
import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
from types import SimpleNamespace
from typing import Any, List

import numpy as np


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT.parent / "build"
UPSTREAM = BUILD / "immortal-upstream"
WEIGHTS = ROOT / "assets" / "bots" / "immortal-v1.bin"
BOOST_SOURCE = BUILD / "rlgym" / "rlgym" / "rocket_league" / "common_values.py"
MSVC = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat")
RANKS = ("Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "GC", "SSL")
AXES = ("throttle", "steer", "pitch", "yaw", "roll", "jump", "boost", "handbrake")
WORLD_SIZE = 82


def upstream_class(path, name, bindings):
    # Execute just the pinned upstream class bodies, without bringing in Torch or RLBot.
    tree = ast.parse(path.read_text(encoding="utf-8"))
    classes = [node for node in tree.body if isinstance(node, ast.ClassDef)]
    module = ast.Module(body=classes, type_ignores=[])
    namespace = dict(np=np, math=math, Any=Any, List=List, **bindings)
    exec(compile(module, str(path), "exec"), namespace)
    return namespace[name]


def boost_locations():
    tree = ast.parse(BOOST_SOURCE.read_text(encoding="utf-8"))
    node = next(node for node in tree.body if isinstance(node, ast.Assign)
                and any(isinstance(t, ast.Name) and t.id == "BOOST_LOCATIONS" for t in node.targets))
    locations = np.array(ast.literal_eval(node.value), dtype=np.float32)
    assert locations.shape == (34, 3)
    return locations


def reference_cases(upstream=UPSTREAM):
    builder = upstream_class(upstream / "obs" / "advanced_obs.py", "ExpandAdvancedObs",
                             dict(common_values=SimpleNamespace(ORANGE_TEAM=1),
                                  PlayerData=object, GameState=object, PhysicsObject=object))()
    actions = upstream_class(upstream / "action" / "actionparser.py", "ImmortalAction", {})()._lookup_table
    assert actions.shape == (126, 8)
    rng = np.random.default_rng(33460)

    def body(position, velocity, spin, sign=1, heading=None, up=None):
        rotation = np.array((sign, sign, 1))
        data = SimpleNamespace(position=np.array(position) * rotation,
                               linear_velocity=np.array(velocity) * rotation,
                               angular_velocity=np.array(spin) * rotation)
        if heading is not None:
            data.forward = lambda: np.array(heading) * rotation
            data.up = lambda: np.array(up) * rotation
        return data

    rows, raw = [], []
    for i in range(48):
        team = i % 2
        layout = i % 6
        ball_height = (92.75, 145, 290, 630, 1140, 260)[layout]
        ball_data = ([rng.uniform(-3250, 3250), rng.uniform(-4200, 4200), ball_height],
                     rng.uniform(-1350, 1350, 3), rng.uniform(-4.0, 4.0, 3))
        if layout == 0:
            ball_data[1][2] = 0
        ball = body(*ball_data)
        pads = rng.choice((0, 1), 34, p=(.16, .84))
        players = []
        state = SimpleNamespace(ball=ball, inverted_ball=body(*ball_data, sign=-1),
                                boost_pads=pads, inverted_boost_pads=pads[::-1], players=players)
        encoded = [team, *ball.position, *ball.linear_velocity, *ball.angular_velocity]
        for j in range(2):
            ground = (layout + j) % 4 < 2
            yaw = rng.uniform(-math.pi, math.pi)
            pitch = 0 if ground else rng.uniform(-1.4, 1.4)
            roll = 0 if ground else rng.uniform(-math.pi, math.pi)
            cy, sy = math.cos(yaw), math.sin(yaw)
            cp, sp = math.cos(pitch), math.sin(pitch)
            cr, sr = math.cos(roll), math.sin(roll)
            forward = (cp * cy, cp * sy, sp)
            up = (-cr * sp * cy - sr * sy, -cr * sp * sy + sr * cy, cr * cp)
            pose = ([rng.uniform(-3500, 3500), rng.uniform(-4500, 4500),
                     17 if ground else rng.uniform(120, 1450)],
                    rng.uniform(-1350, 1350, 3), rng.uniform(-5, 5, 3))
            if ground:
                pose[1][2] = 0
                pose[2][:2] = 0
            car = body(*pose, heading=forward, up=up)
            boost, flip, demo = rng.uniform(0, 1), ground or i % 3 == 0, i == 47 and j == 1
            players.append(SimpleNamespace(
                car_id=j, team_num=team ^ j, boost_amount=boost, on_ground=ground,
                has_flip=flip, is_demoed=demo, car_data=car,
                inverted_car_data=body(*pose, sign=-1, heading=forward, up=up)))
            encoded.extend((*car.position, *car.linear_velocity, *car.angular_velocity,
                            *forward, *up, boost, ground, flip, demo))

        previous = actions[(i * 17) % len(actions)] if i else np.zeros(8)
        rows.append(builder.build_obs(players[0], state, previous)[0])
        raw.append(([*encoded, *pads], previous))
    return np.asarray(rows, dtype="<f4"), raw, actions


def write_fixture(path):
    from export_immortal_weights import archive_forward, read_actor

    expected, cases, actions = reference_cases()
    rng = np.random.default_rng(42354)
    random_rows = rng.normal(0, 1, (64, expected.shape[1])).astype("<f4")
    observations = np.vstack((expected, random_rows))
    logits = archive_forward(read_actor(UPSTREAM / "jit.pt"), observations)
    with path.open("wb") as stream:
        stream.write(struct.pack("<II", len(cases), len(random_rows)))
        stream.write(boost_locations().astype("<f4").tobytes())
        stream.write(actions.astype("<f4").tobytes())
        for (world, previous), row, output in zip(cases, expected, logits):
            assert len(world) == WORLD_SIZE
            for values in (world, previous, row, output):
                stream.write(np.asarray(values, dtype="<f4").tobytes())
        for row, output in zip(random_rows, logits[len(cases):]):
            stream.write(row.tobytes())
            stream.write(output.astype("<f4").tobytes())


def compile_tests(directory, bridge):
    source = ROOT / "tests" / "NeuralBotTests.cpp"
    extension = ".dll" if bridge else ".exe"
    target = directory / ("NeuralBotBridge" if bridge else "NeuralBotTests")
    target = target.with_suffix(extension)
    options = ["/nologo", "/std:c++20", "/O2", "/fp:precise", "/EHsc", "/W4", "/WX", "/utf-8",
               str(source), f"/Fe:{target}", f"/Fo:{target.with_suffix('.obj')}"]
    if bridge:
        options += ["/LD", "/DNEURAL_BOT_TEST_BRIDGE"]
    if shutil.which("cl"):
        subprocess.run(["cl", *options], cwd=directory, check=True)
    else:
        # Use a batch file so the compiler and environment setup share a cmd session.
        command = directory / ("bridge.cmd" if bridge else "tests.cmd")
        command.write_text(
            f'@call "{MSVC}" -no_logo -arch=x64 -host_arch=x64\n@if errorlevel 1 exit /b %errorlevel%\n'
            + subprocess.list2cmdline(["cl", *options]) + "\n", encoding="utf-8")
        subprocess.run(f'cmd.exe /d /s /c ""{command}""', cwd=directory, check=True)
    return target


class Bridge:
    def __init__(self, library):
        self.lib = ct.CDLL(str(library))
        fptr = ct.POINTER(ct.c_float)
        self.lib.make_model.argtypes, self.lib.make_model.restype = [ct.c_wchar_p], ct.c_void_p
        self.lib.free_model.argtypes, self.lib.free_model.restype = [ct.c_void_p], None
        self.lib.make_bot.argtypes = [ct.c_void_p, ct.c_int, ct.c_uint32, ct.c_int]
        self.lib.make_bot.restype = ct.c_void_p
        self.lib.free_bot.argtypes, self.lib.free_bot.restype = [ct.c_void_p], None
        self.lib.bot_step.argtypes = [ct.c_void_p, ct.c_int, fptr, fptr]
        self.lib.bot_step.restype = None
        self.model = self.lib.make_model(str(WEIGHTS))
        if not self.model:
            raise ValueError(f"Native model failed to load {WEIGHTS}")
        self.world = (ct.c_float * WORLD_SIZE)()
        self.output = (ct.c_float * 8)()

    def step(self, bot, frame, world):
        self.world[:] = world
        self.lib.bot_step(bot, frame, self.world, self.output)
        return tuple(self.output)


def xyz(v):
    return v.x, v.y, v.z


def sim_physics(state):
    return (*xyz(state.pos), *xyz(state.vel), *xyz(state.ang_vel))


def sim_car(state):
    return (*sim_physics(state), *xyz(state.rot_mat.forward), *xyz(state.rot_mat.up),
            state.boost / 100, state.is_on_ground, state.has_flip_or_jump(), state.is_demoed)


def order_pads(arena, coordinates):
    raw = arena.get_boost_pads()
    positions = np.array([xyz(p.get_pos()) for p in raw])
    squared_distances = ((coordinates[:, None, :] - positions[None, :, :]) ** 2).sum(axis=-1)
    indices = squared_distances.argmin(axis=1)
    errors = np.sqrt(squared_distances[np.arange(len(coordinates)), indices])
    assert len(raw) == len(set(indices)) == len(coordinates) == 34
    assert max(errors) <= 2.1, f"Unexpected pad position difference: {max(errors)} uu"
    return [raw[int(i)] for i in indices], float(max(errors))


# Authored comparison starts, not replay reruns. The other car is live in every trial.
# Blue defends -Y. Orange defends +Y. Goals are counted by goal-line direction.
OPENINGS = {
    "ground pickup": ((-630, -1900, 17, 1.13, 62), (940, 2050, 17, -1.95, 57),
                      (-140, -990, 94), (135, 635, 0)),
    "rolling shot": ((110, -3930, 17, 0.92, 66), (470, -1290, 17, -1.78, 55),
                     (250, -2350, 94), (0, -1320, 0)),
    "rising bounce": ((-660, -1560, 17, 1.15, 77), (440, 1750, 17, -1.62, 72),
                      (-200, -470, 240), (160, 420, 640)),
    "low pop": ((-320, -1920, 17, 1.45, 78), (1230, 1370, 17, -1.92, 70),
                (-190, -1090, 320), (50, 270, 330)),
    "aerial defense": ((0, -4020, 17, 1.57, 91), (-140, -1770, 17, -1.45, 56),
                       (150, -2400, 780), (30, -1220, 240)),
    "sidewall exit": ((-3140, -1160, 17, 1.4, 86), (-1290, 920, 17, -1.92, 62),
                      (-3640, 370, 565), (540, 525, 410)),
}


def reset(rs, arena, cars, setup, mirror, reverse):
    sign = -1 if mirror else 1
    team = -1 if reverse else 1
    blue, orange, location, velocity = setup
    for car, (x, y, z, yaw, boost) in zip(cars, (orange, blue) if reverse else (blue, orange)):
        state = rs.CarState()
        state.pos = rs.Vec(sign * team * x, team * y, z)
        state.rot_mat = rs.Angle(math.atan2(team * math.sin(yaw), team * sign * math.cos(yaw)),
                                 0, 0).as_rot_mat()
        state.boost = boost
        state.is_on_ground = True
        car.set_state(state)
    ball = rs.BallState()
    ball.pos = rs.Vec(sign * team * location[0], team * location[1], location[2])
    ball.vel = rs.Vec(sign * team * velocity[0], team * velocity[1], velocity[2])
    arena.ball.set_state(ball)


def threatened_goals(arena, ball):
    on_target = arena.is_ball_probably_going_in(2.0)
    return on_target and ball.vel.y < 0, on_target and ball.vel.y > 0


def trial(rs, bridge, rank, opening, mirror, reverse, seed, ticks, coordinates):
    arena = rs.Arena(rs.GameMode.SOCCAR, tick_rate=120)
    cars = (arena.add_car(rs.Team.BLUE), arena.add_car(rs.Team.ORANGE))
    pads, error = order_pads(arena, coordinates)
    bot_team = int(reverse)
    reset(rs, arena, cars, OPENINGS[opening], mirror, reverse)
    bots = [bridge.lib.make_bot(bridge.model, rank if i == bot_team else 4, seed + i, 1)
            for i in range(2)]
    touches, saves, aerial_touches = [0, 0], [0, 0], [0, 0]
    last_contact = [-100, -100]
    peak_air, peak_speed = 0., 0.
    speed_sum = 0.
    ground_time = air_boost = boost_ticks = 0
    goal = None
    first_touch = None
    try:
        if not all(bots):
            raise RuntimeError("Could not allocate native bot")
        state = [c.get_state() for c in cars]
        ball = arena.ball.get_state()
        threatened = threatened_goals(arena, ball)
        for frame in range(ticks):
            # Both bots observe the same world before either car advances.
            active = [pad.get_state().is_active for pad in pads]
            ball_data = sim_physics(ball)
            car_data = [sim_car(car) for car in state]
            for i, (car, bot) in enumerate(zip(cars, bots)):
                output = bridge.step(bot, frame, (i, *ball_data, *car_data[i], *car_data[1 - i], *active))
                car.set_controls(rs.CarControls(**dict(zip(AXES, output[:5] + tuple(map(bool, output[5:]))))))
                if i == bot_team and output[6]:
                    boost_ticks += 1
                    air_boost += int(not state[i].is_on_ground)
            arena.step(1)
            state = [c.get_state() for c in cars]
            ball = arena.ball.get_state()
            measured = state[bot_team]
            speed = math.hypot(*xyz(measured.vel))
            peak_speed = max(speed, peak_speed)
            speed_sum += speed
            ground_time += int(measured.is_on_ground)
            if not measured.is_on_ground:
                peak_air = max(peak_air, measured.pos.z)

            on_target = threatened_goals(arena, ball)
            for i, car in enumerate(state):
                hit = car.ball_hit_info
                if hit.is_valid and hit.tick_count_when_hit == arena.tick_count - 1:
                    # Merge consecutive contact physics ticks into one touch episode.
                    if frame - last_contact[i] > 4:
                        touches[i] += 1
                        aerial_touches[i] += int(not car.is_on_ground and car.pos.z >= 220)
                        if i == bot_team and first_touch is None:
                            first_touch = (frame + 1) / 120
                    if threatened[i] and not on_target[i]:
                        saves[i] += 1
                    last_contact[i] = frame
            threatened = on_target

            if arena.blue_score or arena.orange_score:
                goal = 0 if arena.blue_score else 1
                break
    finally:
        for bot in bots:
            bridge.lib.free_bot(bot)

    elapsed = frame + 1
    return dict(touches=touches[bot_team], opponent_touches=touches[1 - bot_team],
                aerial=aerial_touches[bot_team], goals=int(goal == bot_team),
                conceded=int(goal == 1 - bot_team), saves=saves[bot_team],
                air=peak_air, speed=peak_speed, mean_speed=speed_sum / elapsed,
                ground=ground_time / elapsed, boost=boost_ticks, air_boost=air_boost,
                pad_error=error, first_touch=first_touch)


def simulate(bridge, trials, seconds, selected_ranks):
    sys.path.insert(0, str(BUILD / "simlib"))
    import RocketSim as rs

    assert version("RocketSim") == "2.2.1"
    rs.init(str(BUILD / "rlgym" / "rlgym" / "rocket_league" / "sim" / "collision_meshes"))
    coordinates = boost_locations()
    results = defaultdict(list)
    for rank in selected_ranks:
        for opening in OPENINGS:
            for repeat in range(trials):
                data = trial(rs, bridge, rank, opening, mirror=bool(repeat % 2),
                             reverse=bool((repeat + int(opening in ("rolling shot", "sidewall exit"))) % 2),
                             seed=9123 + repeat * 113, ticks=round(seconds * 120), coordinates=coordinates)
                results[rank].append(data)
                first = "--" if data["first_touch"] is None else f'{data["first_touch"]:.2f}s'
                print(f'{RANKS[rank]:>8} {opening:>14} {repeat + 1}: touches '
                      f'{data["touches"]}-{data["opponent_touches"]}, first {first}, '
                      f'goals {data["goals"]}-{data["conceded"]}, saves {data["saves"]}, '
                      f'air {data["air"]:.0f} uu, peak {data["speed"]:.0f} uu/s')
    print("RocketSim 2.2.1, 120 Hz, vs Diamond. Touch episodes merge gaps <=4 ticks. "
          "A save is a touch that removes an immediate RocketSim goal prediction.")
    print("Rank     n  touch aerial GF GA save  max-air  peak-speed mean-speed Ground% Boost-ticks Air-boost")
    for rank in selected_ranks:
        rows = results[rank]
        total = {key: sum(row[key] for row in rows) for key in
                 ("touches", "aerial", "goals", "conceded", "saves", "boost", "air_boost")}
        print(f'{RANKS[rank]:8} {len(rows):2} {total["touches"]:6} {total["aerial"]:6} '
              f'{total["goals"]:2} {total["conceded"]:2} {total["saves"]:4} '
              f'{max(row["air"] for row in rows):8.0f} {max(row["speed"] for row in rows):11.0f} '
              f'{np.mean([row["mean_speed"] for row in rows]):10.0f} '
              f'{100 * np.mean([row["ground"] for row in rows]):7.1f} '
              f'{total["boost"]:11} {total["air_boost"]:9}')
    print(f'34/34 RocketSim pads matched RLGym, maximum offset '
          f'{max(row["pad_error"] for rows in results.values() for row in rows):.1f} uu')
    if all(rank in results for rank in (0, 2, 4, 7)):
        assert all(row["air_boost"] == 0 for row in results[0])
        assert sum(row["touches"] for row in results[0]) > 0
        assert sum(row["air_boost"] for row in results[7]) > 0
        assert max(row["air"] for row in results[7]) > max(row["air"] for row in results[0]) + 200
        assert sum(row["aerial"] for row in results[7]) > sum(row["aerial"] for row in results[0])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--parity-only", action="store_true")
    parser.add_argument("--ranks", type=int, nargs="+", choices=range(8), default=[0, 2, 4, 7])
    parser.add_argument("--repeats", type=int, default=2)
    parser.add_argument("--seconds", type=float, default=10.)
    args = parser.parse_args()
    if args.repeats < 1 or not math.isfinite(args.seconds) or args.seconds < 1:
        parser.error("Run at least one trial with at least one simulated second")

    with tempfile.TemporaryDirectory(prefix="bettertraining-neural-") as temporary:
        directory = Path(temporary)
        fixture = directory / "reference.bin"
        write_fixture(fixture)
        test = compile_tests(directory, bridge=False)
        subprocess.run([str(test), str(WEIGHTS), str(fixture)], check=True)
        if not args.parity_only:
            bridge = Bridge(compile_tests(directory, bridge=True))
            try:
                simulate(bridge, args.repeats, args.seconds, args.ranks)
            finally:
                bridge.lib.free_model(bridge.model)
                # Windows keeps loaded DLL files locked until the library is unloaded.
                import _ctypes
                _ctypes.FreeLibrary(bridge.lib._handle)


if __name__ == "__main__":
    main()
