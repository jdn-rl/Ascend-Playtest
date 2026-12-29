"""Turns the runs LabSolver saved into src/MechanicsLabRuns.h: Sensei's demonstrations for the newer mechanics.

    python record_lab_runs.py <folder of .run files> [--write <header> --meshes <RocketSim collision meshes>]

    python record_lab_runs.py <folder of .run files> --patch <header> <run> [<run> ...]

--patch puts only the named runs into the header, with the cuts that use them, and leaves the rest as it is.
Without --write or --patch it prints each run's events, which is how the cuts below were chosen.
"""
import math, pathlib, sys

NAMES = ["wavedash", "zapDash", "chainDash", "stall", "dribble", "powerShot", "flick45", "musty", "breezi",
         "airDribble", "ceilingShot", "ceilingFall", "flipReset", "popReset", "doubleTap", "doubleReset", "waveLand", "zapLand"]
# Runs whose cuts are in src/MechanicsLabTrack.h.
EXTRA = ["frontFlick", "groundAirDribble"]


class Tick:
    def __init__(self, line):
        v = [float(x) for x in line.split()]
        take = lambda i: v[i:i + 3]
        self.pos, self.fwd, self.right, self.up, self.vel, self.spin = (take(i) for i in range(0, 18, 3))
        self.ball, self.ball_vel, self.ball_spin = take(18), take(21), take(24)
        self.throttle, self.steer, self.pitch, self.yaw, self.roll = v[27:32]
        self.jump, self.boost, self.slide, self.ground, self.flip, self.double, self.has, self.touch = (int(x) for x in v[32:40])


def dist(a, b):
    return math.dist(a, b)


def load(folder, name):
    return [Tick(l) for l in pathlib.Path(folder, name + ".run").read_text().splitlines()]


def events(ticks):
    """Ordered (time, name) pairs."""
    found, last_touch, last_reset = [], -99, -99
    for i in range(1, len(ticks)):
        a, b, t = ticks[i - 1], ticks[i], i / 120
        if b.jump and not a.jump:
            found.append((t, "jump" if b.ground or not b.flip else "press"))
        if b.flip and not a.flip:
            found.append((t, "flip"))
        if b.touch and i - last_touch > 10 and b.pos[2] > 30:
            found.append((t, "touch"))
        if b.touch:
            last_touch = i
        on_ball = b.ground and b.pos[2] > 250 and abs(b.pos[0]) < 3900 and dist(b.pos, b.ball) < 165
        if on_ball and i - last_reset > 20:
            found.append((t, "reset"))
        if on_ball:
            last_reset = i
        if b.ground and not a.ground and not on_ball:
            where = "ceiling" if b.up[2] < -.7 else "wall" if abs(b.up[2]) < .5 else "land"
            found.append((t, where))
        if a.ground and not b.ground and not b.jump and b.up[2] < -.7:
            found.append((t, "drop"))
        if a.ball_vel[1] > 0 > b.ball_vel[1] and b.ball[1] > 4900:
            found.append((t, "board"))
    return found


if __name__ == "__main__" and "--write" not in sys.argv and "--patch" not in sys.argv:
    for n in NAMES:
        ticks = load(sys.argv[1], n)
        print(f"{n:12} {len(ticks) / 120:.2f}s", " ".join(f"{t:.2f}:{e}" for t, e in events(ticks)))


# drill: (run, from, to, up to five call-out times in run seconds). -1 skips one.
# Starts after the first tenths keep the demonstration short. Ball drills may begin in the middle of a run.
CUTS = {
    "waveLean": ("waveLand", .20, 2.00, (.50, .90, 1.42, -1, -1)),
    "waveFlip": ("wavedash", .20, 2.20, (.50, .90, 1.44, 1.60, -1)),
    "wavedash": ("wavedash", .20, 2.20, (.50, .90, 1.44, 1.60, -1)),
    "zapLean": ("zapLand", .20, 2.00, (.50, .80, 1.40, -1, -1)),
    "zapJump": ("zapDash", .20, 1.61, (.50, .80, 1.40, 1.52, -1)),
    "zapDash": ("zapDash", .20, 2.50, (.50, .80, 1.40, 1.60, 1.80)),
    "chainSide": ("chainDash", .30, 1.71, (.70, 1.00, 1.62, 1.69, -1)),
    "chainDouble": ("chainDash", 1.69, 2.95, (1.72, 1.79, 2.10, 2.75, -1)),
    "chainDash": ("chainDash", .30, 3.20, (.70, 1.62, 1.76, 2.10, 2.75)),
    "stallSpin": ("stall", .0, 1.00, (.10, .77, -1, -1, -1)),
    "stallPress": ("stall", .0, 2.00, (.10, .77, 1.00, 1.15, -1)),
    "stall": ("stall", .0, 3.00, (.10, .77, 1.00, 1.15, 2.70)),
    "carry": ("dribble", .0, 3.20, (.05, 1.20, 2.40, -1, -1)),
    "dribbleTurn": ("dribble", 1.0, 5.20, (1.10, 2.10, 3.10, 4.30, -1)),
    "dribble": ("dribble", .0, 7.20, (.05, 2.10, 3.10, 5.20, -1)),
    "powerFlip": ("powerShot", .0, 1.10, (.20, .80, .95, -1, -1)),
    "powerCancel": ("powerShot", .0, 1.90, (.20, .80, .95, 1.11, -1)),
    "powerShot": ("powerShot", .0, 2.05, (.20, .80, .95, 1.11, 1.50)),
    "flickTurn": ("flick45", 3.36, 4.25, (3.76, 3.88, 4.24, -1, -1)),
    "flickFlip": ("flick45", 3.36, 5.84, (3.76, 3.88, 4.26, 4.33, -1)),
    "flick45": ("flick45", .0, 5.84, (.20, 2.40, 3.76, 4.26, 4.33)),
    "mustyTilt": ("musty", 3.35, 4.65, (3.75, 3.90, 4.40, -1, -1)),
    "mustyFlip": ("musty", 3.35, 5.80, (3.75, 3.90, 4.40, 4.68, -1)),
    "musty": ("musty", 2.05, 5.90, (2.40, 3.75, 4.40, 4.68, -1)),
    "breeziSpin": ("breezi", .20, 1.81, (.60, 1.00, 1.66, -1, -1)),
    "breeziFlip": ("breezi", .20, 2.95, (.60, 1.00, 1.66, 1.83, 2.05)),
    "breezi": ("breezi", .0, 2.95, (.10, .60, 1.00, 1.83, 2.05)),
    "wallTouch": ("airDribble", .0, 3.70, (.20, 1.60, 3.22, 3.25, -1)),
    "airCarry": ("airDribble", 3.86, 5.82, (3.96, 4.57, 5.15, 5.50, -1)),
    "airDribble": ("airDribble", .0, 7.98, (.20, 1.60, 3.22, 4.57, 5.50)),
    "ceilingLand": ("ceilingShot", 3.30, 4.62, (3.40, 3.95, 4.36, -1, -1)),
    "ceilingFlip": ("ceilingShot", 4.72, 7.30, (4.82, 5.20, 5.60, -1, -1)),
    "ceilingShot": ("ceilingShot", .0, 7.36, (.20, 3.08, 3.70, 4.36, 5.60)),
    "resetWheels": ("flipReset", 3.70, 4.96, (3.80, 4.40, 4.66, -1, -1)),
    "resetUse": ("flipReset", 4.96, 7.00, (4.95, 5.66, 5.74, -1, -1)),
    "flipReset": ("flipReset", .0, 7.92, (.20, 1.60, 3.43, 4.70, 5.66)),
    "popWall": ("popReset", .0, 3.78, (.10, 1.90, 3.39, 3.42, -1)),
    "popWheels": ("popReset", 3.58, 4.68, (3.68, 4.18, 4.52, -1, -1)),
    "popFlip": ("popReset", 4.47, 5.85, (4.52, 4.71, 4.92, -1, -1)),
    "popReset": ("popReset", .0, 8.23, (.20, 3.39, 4.52, 4.71, 4.92)),
    "tapBoard": ("doubleTap", .0, 4.45, (.20, 1.00, 1.74, 2.40, 4.22)),
    "tapRead": ("doubleTap", 3.10, 5.25, (3.20, 4.22, 4.58, -1, -1)),
    "doubleTap": ("doubleTap", .0, 5.25, (.20, 1.74, 2.60, 4.22, 4.58)),
    "chainFlip": ("doubleReset", 3.36, 3.95, (3.40, 3.49, 3.66, -1, -1)),
    "doubleReset": ("doubleReset", .0, 6.60, (1.70, 3.21, 3.49, 3.66, 4.68)),
}


def quaternion(t):
    """Rotation whose columns are the car's forward, right and up."""
    m = [[t.fwd[i], t.right[i], t.up[i]] for i in range(3)]
    trace = m[0][0] + m[1][1] + m[2][2]
    if trace > 0:
        s = math.sqrt(trace + 1) * 2
        q = [s / 4, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s]
    else:
        i = max(range(3), key=lambda k: m[k][k])
        j, k = (i + 1) % 3, (i + 2) % 3
        s = math.sqrt(max(0, 1 + m[i][i] - m[j][j] - m[k][k])) * 2
        q = [(m[k][j] - m[j][k]) / s, 0, 0, 0]
        q[i + 1], q[j + 1], q[k + 1] = s / 4, (m[j][i] + m[i][j]) / s, (m[k][i] + m[i][k]) / s
    size = math.sqrt(sum(x * x for x in q))
    return [x / size for x in q]


def rows(ticks):
    # Wheels can leave the ball after a single tick. Held for three, so playback at any frame rate sees the reset.
    for i in range(len(ticks) - 1, 1, -1):
        on_ball = lambda t: t.ground and t.pos[2] > 250 and abs(t.pos[0]) < 3900 and dist(t.pos, t.ball) < 165
        if on_ball(ticks[i - 1]) or on_ball(ticks[i - 2]):
            ticks[i].ground = 1
    kept, last, last_at = [], None, -9
    for i, t in enumerate(ticks):
        bits = t.jump | t.boost << 1 | t.slide << 2 | t.ground << 3 | t.flip << 4 | t.double << 5 | t.has << 6
        stick = (round(100 * (t.steer if t.ground else t.yaw)), round(-100 * t.pitch), round(100 * t.roll))
        moved = last and max(abs(a - b) for a, b in zip(stick, last[1])) > 60 and i - last_at > 1
        knocked = i and dist(t.ball_vel, ticks[i - 1].ball_vel) > 150
        # One row every 33 ms, plus one wherever the inputs, the car's state or the ball's path changes.
        if not (i % 4 == 0 or not last or bits != last[0] or moved or knocked or i + 1 == len(ticks)):
            continue
        last, last_at = (bits, stick), i
        q = quaternion(t)
        touched = any(x.touch for x in ticks[max(0, i - 3):i + 1])
        kept.append("{%.4ff,%.1ff,%.1ff,%.1ff,%.4ff,%.4ff,%.4ff,%.4ff,%.1ff,%.1ff,%.1ff,%d,%d,%d,%d}" % (
            i / 120, *t.pos, *q, *t.ball, *(max(-100, min(100, s)) for s in stick), bits | touched << 7))
    return kept


def diagonal_flick(meshes):
    """Replay the no-roll version from a settled carry at 120 Hz."""
    import RocketSim as rs
    rs.init(str(meshes))
    arena = rs.Arena(rs.GameMode.SOCCAR)
    car = arena.add_car(rs.Team.BLUE)
    start = rs.CarState()
    start.pos, start.vel = rs.Vec(1081, 1057, 17), rs.Vec(0, 1410, 0)
    start.rot_mat = rs.Angle(math.pi / 2, 0, 0).as_rot_mat()
    start.boost = 100
    car.set_state(start)
    ball = rs.BallState()
    ball.pos, ball.vel = rs.Vec(1073, 1101, 150), rs.Vec(-47, 1399, 0)
    arena.ball.set_state(ball)
    ticks = []
    for n in range(272):
        dodge = 78 <= n < 82
        control = rs.CarControls(throttle=1, jump=18 <= n < 37 or dodge,
                                 yaw=-1 if 18 <= n < 68 else .7 if dodge else 0, pitch=int(dodge))
        car.set_controls(control)
        arena.step(1)
        c, b = car.get_state(), arena.ball.get_state()
        vectors = [c.pos, c.rot_mat.forward, c.rot_mat.right, c.rot_mat.up, c.vel, c.ang_vel, b.pos, b.vel, b.ang_vel]
        hit = c.ball_hit_info
        touch = hit.is_valid and hit.tick_count_when_hit == arena.tick_count - 1
        values = [x for vector in vectors for x in vector.as_tuple()]
        values.extend([1, 0, control.pitch, control.yaw, 0, int(control.jump), 0, 0, int(c.is_on_ground),
                       int(c.is_flipping), int(c.has_double_jumped), int(c.has_flip_or_jump()), int(touch)])
        ticks.append(Tick(" ".join(map(str, values))))
    return ticks


def cut_line(drill):
    run, start, end, beats = CUTS[drill]
    return "    {%sRun, %.2ff, %.2ff, {%s}}, // %s" % (run, start, end, ", ".join("%.2ff" % b for b in beats), drill)


def patch(folder, header, names):
    path = pathlib.Path(header)
    lines = path.read_text().split("\n")
    for name in names:
        head = "inline constexpr RunRow %sRun[]{" % name
        block = [head] + ",\n".join(rows(load(folder, name))).split("\n")
        block[-1] += "};"
        if head in lines:
            start = lines.index(head)
            end = next(i for i in range(start, len(lines)) if lines[i].endswith("}};"))
            lines[start:end + 1] = block
        else:
            at = lines.index("// In the order of Drill, from the first recorded one.") - 1
            lines[at:at] = block
        for drill, cut in CUTS.items():
            if cut[0] == name:
                lines[next(i for i, l in enumerate(lines) if l.split("//")[-1].strip().split(":")[0] == drill and l.startswith("    {"))] = cut_line(drill)
    path.write_text("\n".join(lines), newline="\n")


def write(folder, header, meshes):
    out = ["#pragma once", "",
           "// Generated by tests/sim/record_lab_runs.py from runs LabSolver found in RocketSim. Do not edit by hand.",
           "// Simulated cars and balls, not recorded gameplay: time, car position, rotation (w x y z), ball position,",
           "// stick right/forward, air roll, then one bit each for jump, boost, powerslide, wheels down, flipping,",
           "// double jumped, flip available and ball touched.", "",
           "#include <array>", "#include <cstdint>", "#include <span>", "", "namespace ascend::lab::demo {", "",
           "struct RunRow { float time, x, y, z, qw, qx, qy, qz, bx, by, bz; signed char stickX, stickY, roll; std::uint8_t state; };",
           "struct Cut { std::span<const RunRow> rows; float from, to; std::array<float, 5> beats; }; // Seconds into the run, -1 for none.", ""]
    count = 0
    for name in NAMES + EXTRA:
        ticks = load(folder, name)
        if name == "flick45":
            # Keep the rolling feed, replace the old tornado spin after the catch.
            ticks = ticks[:433] + diagonal_flick(meshes)
        kept = rows(ticks)
        count += len(kept)
        out += ["inline constexpr RunRow %sRun[]{" % name, ",\n".join(kept) + "};"]
    out += ["", "// In the order of Drill, from the first recorded one.", "inline constexpr std::array<Cut, %d> cuts{{" % len(CUTS)]
    out += [cut_line(drill) for drill in CUTS]
    out += ["}};", "", "} // namespace ascend::lab::demo", ""]
    pathlib.Path(header).write_text("\n".join(out), newline="\n")
    print(count, "rows")


if __name__ == "__main__" and "--patch" in sys.argv:
    at = sys.argv.index("--patch")
    patch(sys.argv[1], sys.argv[at + 1], sys.argv[at + 2:])
elif __name__ == "__main__" and "--write" in sys.argv:
    if "--meshes" not in sys.argv:
        raise SystemExit("Specify --meshes for the 45 degree flick simulation.")
    write(sys.argv[1], sys.argv[sys.argv.index("--write") + 1], sys.argv[sys.argv.index("--meshes") + 1])
