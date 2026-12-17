from hashlib import sha256
from struct import pack

hits = cd = score = 0
for tick, buttons in enumerate((2, 2, 0, 2), 1):
    before = pack("<IIQffIIQqQq", 1, 2, tick, 0., 0., buttons, 1, 1, hits, 2, cd)
    delta = 0
    if cd:
        cd -= 1
    elif buttons & 2:
        hits += 1
        cd, delta = 2, 5
    score += delta
    after = pack("<IIiifIII64sQqQq", 1, 2, delta, 0, 1., 0, 0, 0, b"", 1, hits, 2, cd)
    assert len(before) == 64 and len(after) == 128
    print(tick, before.hex(), after.hex(), sha256(after).hexdigest())
assert (score, hits, cd) == (10, 2, 2)
