"""Writes the recorded sample rows Ascend builds in: src/data/defense_*.bin.

Each row is a defense::recorded::Sample as it lies in memory: time, position, velocity, angular velocity and
rotation (w x y z) as 14 floats, the boost flag, then three bytes of padding. DefenseData.cpp reads them back.
"""
import struct

ROW = struct.Struct("<14f?3x")


def pack(values, boosting):
    """One row from its 14 numbers, given as the rounded text the headers use for the same values."""
    return ROW.pack(*map(float, values), bool(boosting))


def write(src, stem, arrays):
    """Writes arrays, [(C++ name, [row, ...])], to src/data/defense_<stem>.bin and returns the header lines
    that declare and fill them."""
    data = src / "data"
    data.mkdir(exist_ok=True)
    (data / f"defense_{stem}.bin").write_bytes(b"".join(row for _, rows in arrays for row in rows))
    names = [name for name, _ in arrays]
    listed = ",\n".join("    " + ", ".join(names[i:i + 6]) for i in range(0, len(names), 6))
    return ([f"// The rows are in data/defense_{stem}.bin, in the order declared here."]
            + [f"ASCEND_SAMPLE_ROWS({name}, {len(rows)});" for name, rows in arrays]
            + [f"inline const bool k{stem.title()}Loaded = loadSamples(SampleData::{stem}, {{\n{listed}}});"])
