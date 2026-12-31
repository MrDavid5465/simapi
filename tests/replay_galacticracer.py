#!/usr/bin/env python3
"""Replay Galactic Racer frames into a file at game speed.  replay_galacticracer.py RECORDING OUT [START [COUNT]]
RECORDING holds raw frames back to back, version 3 or version 2 (whose event counters are worked out here)."""
import struct, sys, time
src, out = sys.argv[1:3]
start, count = (int(v) for v in (sys.argv[3:] + ["0", "1000000000"][len(sys.argv) - 3:]))
data = open(src, "rb").read()
version, size = struct.unpack_from("<HH", data, 4)
AIR, COLL = 30 + 4 * 17, 30 + 37 * 4 + 8
impacts = landings = 0; speed = ix = iy = airtime = last_air = 0.0; last = {}
with open(out, "wb", buffering=0) as f:
    due = time.monotonic()
    for i in range(start, min(start + count, len(data) // size)):
        b = data[i * size:(i + 1) * size]
        if version == 2:
            flags, = struct.unpack_from("<I", b, 24); n = min(b[29], 4)
            hits = [struct.unpack_from("<ff4xfi", b, COLL + 33 * k + 12) for k in range(n)] if flags & 1 else []
            new = [(v, x, y) for x, y, v, k in hits if v - last.get(k, 0) > 50]; last = {k: v for x, y, v, k in hits}
            if new: impacts += 1; speed, ix, iy = max(new); speed /= 100
            air, = struct.unpack_from("<f", b, AIR)
            if air == 0 and last_air > 0.15: landings += 1; airtime = last_air
            last_air = air
            b = b[:4] + struct.pack("<HH", 3, 346) + b[8:318] + struct.pack("<IfffIf", impacts, speed, ix, iy, landings, airtime) + b[8:12]
        f.seek(0); f.write(b)
        due += struct.unpack_from("<f", b, 20)[0]; time.sleep(max(0, due - time.monotonic()))
print(f"replayed; impacts {impacts}, landings {landings}")
