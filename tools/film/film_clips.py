"""Films the Mechanics Lab clips in a running Rocket League.

    python tools/film/film_clips.py <raw folder> <clip folder> [mechanic id ...]

The game must be open with a plugin built with -DASCEND_LAB_STUDIO=ON. For each mechanic this records the game
window, asks the plugin to play Sensei's run, finds the frame where the corner square turns green, and cuts a
short loop from the middle of the picture. `--cut` reuses the raw recordings and only cuts them again.
"""
import os
import pathlib
import re
import subprocess
import sys
import time

LEAD, TAIL, FPS = 0.4, 0.6, 30          # LEAD matches clipLead in src/MechanicsLabStage.h.
CROP = "1300:732:310:174"               # Clear of the boost meter and the corner square.
SIZE = "640:360"
DATA = pathlib.Path(os.environ["APPDATA"]) / "bakkesmod" / "bakkesmod"
REPO = pathlib.Path(__file__).resolve().parents[2]
BENCH = REPO.parent / "build" / "bench-runs"  # Runs from tests/sim/BenchmarkSolver.cpp, filmed as bench:<id>.


def mechanics():
    rules = (REPO / "src" / "MechanicsLabRules.h").read_text(encoding="utf-8")
    return re.findall(r'PathNode\{"([a-z0-9-]+)"', rules)


def film(name, raw):
    log = DATA / "bakkesmod.log"
    start = log.stat().st_size
    grab = subprocess.Popen(
        ["ffmpeg", "-v", "error", "-y", "-filter_complex",
         "gfxcapture=window_exe='RocketLeague.exe':capture_cursor=0:max_framerate=60,hwdownload,format=bgra,fps=60",
         "-c:v", "h264_nvenc", "-preset", "p5", "-cq", "15", "-pix_fmt", "yuv420p", str(raw)], stdin=subprocess.PIPE)
    time.sleep(1.0)
    if name.startswith("bench:"):
        sys.path.insert(0, str(REPO / "tests" / "sim"))
        import record_lab_runs
        ticks = record_lab_runs.load(BENCH, name[6:])
        goal = next((i for i, t in enumerate(ticks) if t.ball[1] > 5215), len(ticks) - 1)
        rows = record_lab_runs.rows(ticks[:goal + 30])
        (DATA / "data" / "AscendFilmRun.txt").write_text("\n".join(r.strip("{}").replace("f,", " ").replace(",", " ") for r in rows), encoding="ascii")
    (DATA / "data" / "AscendFilm.txt").write_text(name, encoding="ascii")
    done = False
    for _ in range(240):
        time.sleep(0.25)
        with log.open("rb") as file:
            file.seek(start)
            if b"Ascend film: done" in file.read():
                done = True
                break
    grab.communicate(b"q", timeout=30)
    return done


def green_span(raw):
    """First and last second where the corner square is green."""
    pixels = subprocess.run(["ffmpeg", "-v", "error", "-i", str(raw), "-vf", "crop=32:32:8:8,scale=1:1", "-f", "rawvideo",
                             "-pix_fmt", "rgb24", "-"], capture_output=True, check=True).stdout
    frames = [i for i in range(len(pixels) // 3) if pixels[i * 3 + 1] > 150 and pixels[i * 3] < 110]
    return (frames[0] / 60, frames[-1] / 60) if frames else None


def cut(raw, clip):
    span = green_span(raw)
    if not span:
        return None
    start, length = span[0] - LEAD, span[1] - span[0] + LEAD
    fade = 0.14
    subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-ss", f"{start:.3f}", "-i", str(raw), "-t", f"{length:.3f}", "-an",
         "-vf", f"crop={CROP},scale={SIZE}:flags=lanczos,fps={FPS},fade=in:0:d={fade},fade=out:st={length - fade:.3f}:d={fade}",
         "-c:v", "libx264", "-profile:v", "high", "-preset", "veryslow", "-crf", "30", "-maxrate", "650k", "-bufsize", "1300k", "-pix_fmt", "yuv420p", "-g", "60",
         "-map_metadata", "-1", "-movflags", "+faststart", str(clip)], check=True)
    return length


def main():
    args = [a for a in sys.argv[1:] if a != "--cut"]
    raws, clips = pathlib.Path(args[0]), pathlib.Path(args[1])
    raws.mkdir(parents=True, exist_ok=True)
    clips.mkdir(parents=True, exist_ok=True)
    known = mechanics() + [f"bench:{p.stem}" for p in sorted(BENCH.glob("*.run"))]
    for name in args[2:] or mechanics():
        if name not in known:
            sys.exit(f"{name} is not a mechanic. Known: {', '.join(known)}")
        file = name.replace("bench:", "bench-")
        raw = raws / f"{file}.mp4"
        if "--cut" not in sys.argv and not film(name, raw):
            print(f"{name}: the game never finished the run", flush=True)
            continue
        length = cut(raw, clips / f"{name.removeprefix('bench:')}.mp4")
        size = (clips / f"{name.removeprefix('bench:')}.mp4").stat().st_size / 1000 if length else 0
        print(f"{name}: {length:.2f} s, {size:.0f} KB" if length else f"{name}: no green square in the recording", flush=True)


if __name__ == "__main__":
    main()
