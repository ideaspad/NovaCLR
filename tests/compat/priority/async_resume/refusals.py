"""NovaCLR-only images and pending reads. Never load edited images into the reference process."""
from reference import INPUTS, require


def invalid_call(name):
    return ["Resume", name, *(["0"] * len(INPUTS))]


def variants(data):
    token, = [token for token, method in data.moves.items() if method == "AwaitFinally"]
    fields = {name: int(f, 16).to_bytes(4, "little") for f, owner, name, _, _ in data.fields
              if owner == data.spills[0][1]}
    spill = fields[data.spills[0][2]]
    stamp = fields["stamp"]
    body = data.code[token]
    require(data.image.count(body) == 1, "Ambiguous state machine")
    base = data.image.index(body)
    clear = b"\x02\x14\x7d" + spill
    init = clear + b"\x02\x16\x7d" + fields["<>7__wrap2"]
    read = b"\x02\x7b" + spill
    require(body.count(init) == 1 and body.count(read) == 1, "Unknown cleanup layout")
    i, j = body.index(init), body.index(read)
    require(body[j+6] == 0x13, "Expected exception local")
    local = body[j+7]
    require(body.count(bytes([0x11, local, 0x7a])) == 1, "Missing object fallback")

    def edit(offset, old, new):
        require(len(old) == len(new) and old != new and body[offset:].startswith(old), "Invalid edit")
        pos = base + offset
        return data.image[:pos] + new + data.image[pos+len(new):]

    # A Func instance can be assigned to a CLR object but never represents
    # a suspended catch. No other object may be used as an exception ID.
    bad = b"\x02\x02\x7b" + stamp + b"\x7d" + spill + b"\x00\x00"
    yield "non-exception", edit(i, init, bad)
    yield "address", edit(j+1, b"\x7b", b"\x7c")
    # A widened object local loaded from an ordinary field still cannot
    # be thrown, and a taken local address invalidates the exception proof.
    yield "ordinary-throw", edit(j+2, spill, stamp)
    yield "aliased-local", edit(i, clear, bytes([0x12, local, 0x26, 0, 0, 0, 0]))
