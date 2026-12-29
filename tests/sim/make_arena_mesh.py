"""Builds the standard arena's collision mesh for the offline RocketSim checks.

Source: the rl_ball_sym crate (MIT), https://crates.io/crates/rl_ball_sym. Only its data files are read.
Run: python -I tests/sim/make_arena_mesh.py <output.cmf>
The output stays out of Git. Positions are in Bullet units (uu / 50), RocketSim's file format.
"""
import hashlib
import io
import struct
import sys
import tarfile
import urllib.request

URL = "https://static.crates.io/crates/rl_ball_sym/rl_ball_sym-5.0.0.crate"
SHA256 = "396c1725d47c682913eca2422d93eabe225236b0e8a9ec9a8f2b6fb2091dab4f"  # crates.io's checksum


def main(output):
    request = urllib.request.Request(URL, headers={"User-Agent": "curl"})
    crate = urllib.request.urlopen(request).read()
    if hashlib.sha256(crate).hexdigest() != SHA256:
        sys.exit("Unexpected download contents")
    archive = tarfile.open(fileobj=io.BytesIO(crate))

    def read(name, kind):
        data = archive.extractfile(f"rl_ball_sym-5.0.0/assets/standard/standard_{name}_{kind}.bin").read()
        return struct.unpack(f"<{len(data) // 4}{'i' if kind == 'ids' else 'f'}", data)

    triangles, points = [], []
    for name, offset in (("corner", 0), ("goal", -5120), ("ramps_0", 0), ("ramps_1", 0)):
        ids, values = read(name, "ids"), read(name, "vertices")
        for sx, sy in ((1, 1), (-1, 1), (1, -1), (-1, -1)):
            base = len(points)
            points += [(sx * values[i], sy * (values[i + 1] + offset), values[i + 2]) for i in range(0, len(values), 3)]
            for i in range(0, len(ids), 3):
                a, b, c = (base + v for v in ids[i:i + 3])
                triangles.append((a, b, c) if sx * sy > 0 else (a, c, b))
    with open(output, "wb") as out:
        out.write(struct.pack("<ii", len(triangles), len(points)))
        for t in triangles:
            out.write(struct.pack("<iii", *t))
        for p in points:
            out.write(struct.pack("<fff", *(v / 50 for v in p)))
    print(len(triangles), "triangles", len(points), "points")


if __name__ == "__main__":
    main(sys.argv[1])
