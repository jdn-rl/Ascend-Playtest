"""Makes Sensei's voice pack, assets/Sensei/SenseiVoice.pak, from every line he can say.

Runs on a development PC only. Players get the finished pack, so nothing is sent anywhere and nothing is installed.

    MechanicsLabTests --voice-lines > lines.txt
    python make_voice.py lines.txt <folder with kokoro-v1.0.onnx and voices-v1.0.bin> <cache folder> <pack> [voice]

Needs Python 3.10 to 3.13 with `kokoro-onnx` and `soundfile`, and ffmpeg on PATH. The voice is synthetic: Kokoro-82M,
Apache-2.0 (https://huggingface.co/hexgrad/Kokoro-82M). Finished lines are cached, so changing one line takes seconds.

Pack: "ASV1", line count, then for each line a 64-bit FNV-1a hash of its words, offset, size and length in ms, then MP3 data.
"""
import hashlib, pathlib, struct, subprocess, sys

VOICE, SPEED, RATE = "am_michael", 1.04, 24000
# Words the model reads wrongly, spelled the way they sound.
SAY = {"Breezi": "Breezy", "breezi": "breezy", "Wavedash": "Wave dash", "wavedash": "wave dash", "Zap Dash": "Zap dash",
       "backflip": "back flip", "Backflip": "Back flip", "Sensei": "Sen-say"}


def fnv(words):
    value = 0xcbf29ce484222325
    for byte in words.encode():
        value = (value ^ byte) * 0x100000001b3 & 0xffffffffffffffff
    return value


def main():
    lines_file, model, cache, pack = map(pathlib.Path, sys.argv[1:5])
    voice = sys.argv[5] if len(sys.argv) > 5 else VOICE
    lines = [l for l in lines_file.read_text(encoding="utf8").splitlines() if l.strip()]
    cache.mkdir(parents=True, exist_ok=True)
    engine, entries, data = None, [], b""
    for line in lines:
        spoken = line
        for a, b in SAY.items():
            spoken = spoken.replace(a, b)
        key = hashlib.sha1(f"{voice} {SPEED} {spoken}".encode()).hexdigest()[:20]
        mp3 = cache / f"{key}.mp3"
        if not mp3.exists():
            import soundfile
            if engine is None:
                from kokoro_onnx import Kokoro
                engine = Kokoro(str(model / "kokoro-v1.0.onnx"), str(model / "voices-v1.0.bin"))
            samples, rate = engine.create(spoken, voice=voice, speed=SPEED, lang="en-gb" if voice[0] == "b" else "en-us")
            wav = cache / "line.wav"
            soundfile.write(wav, samples, rate)
            # Cut the silence at both ends, keep every line equally loud, and leave a short tail.
            trim = "silenceremove=start_periods=1:start_threshold=-45dB,areverse,silenceremove=start_periods=1:start_threshold=-45dB,areverse"
            subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(wav), "-af", f"{trim},loudnorm=I=-17:TP=-2:LRA=7,apad=pad_dur=0.06",
                            "-ar", str(RATE), "-ac", "1", "-c:a", "libmp3lame", "-b:a", "40k", "-write_xing", "0", "-id3v2_version", "0", str(mp3)], check=True)
        sound = mp3.read_bytes()
        entries.append((fnv(line), len(data), len(sound), round(len(sound) * 8 / 40)))
        data += sound
    assert len({e[0] for e in entries}) == len(entries), "two lines share a hash"
    head = 8 + 20 * len(entries)
    out = b"ASV1" + struct.pack("<I", len(entries)) + b"".join(struct.pack("<QIII", h, head + o, n, ms) for h, o, n, ms in entries) + data
    pack.write_bytes(out)
    print(f"{len(entries)} lines, {sum(e[3] for e in entries) / 1000:.0f} seconds, {len(out) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
