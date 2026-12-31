"""Continuations and protected callers of jmp and tail. transfers."""
import struct


def add_frame_cases(methods, suite):
    def add(name, instructions, signature="00010808", clauses=b""):
        raw, offsets = "", []
        for instruction in instructions.split():
            offsets.append(len(raw) // 2)
            raw += instruction
        methods[name] = dict(token=0x06000001 + len(methods), signature=signature,
                             il=raw, offsets=offsets, eh=clauses.hex().upper())

    def ref(name):
        return struct.pack("<I", methods[name]["token"]).hex().upper()

    def path(name, *offsets):
        method = methods[name]
        return [(method["token"], pos) for pos in (offsets or method["offsets"])]

    def run(name, depth, result, jumps, tails, trace):
        suite[name] = dict(method=name, depth=depth, arg=7, expected=result, budget=256,
                           counters=(jumps, tails, 0), trace=trace, compare=True, collect=True)

    # The caller owns the only catch. Two replaced frames must leave
    # the original call site as its protected instruction.
    add("ThrowNull", "14 7A")
    add("JumpThrow", f"27{ref('ThrowNull')}")
    add("TailThrow", f"02 FE1428{ref('JumpThrow')} 2A")
    catch = bytes((1, 16, 0, 0)) + struct.pack("<HHBHBI", 0, 0, 9, 9, 7, 0x01000003)
    add("CatchTransfer", f"02 28{ref('TailThrow')} 26 DE07 26 1F2A 1000 DE00 02 2A", clauses=catch)
    run("CatchTransfer", 2, 42, 1, 1,
        path("CatchTransfer", 0, 1) + path("TailThrow", 0, 1) + path("JumpThrow") +
        path("ThrowNull") + path("CatchTransfer", 9, 10, 12, 14, 16, 17))

    # Preserve a void continuation through both transfers.
    add("JumpVoid", f"27{ref('Drop')}", "00010108")
    add("TailVoid", f"02 FE1428{ref('JumpVoid')} 2A", "00010108")
    add("ResumeVoid", f"02 28{ref('TailVoid')} 02 17 58 2A")
    run("ResumeVoid", 2, 8, 1, 1,
        path("ResumeVoid", 0, 1) + path("TailVoid", 0, 1) + path("JumpVoid") +
        path("Drop") + path("ResumeVoid", 6, 7, 8, 9))

    # Only the suspended parent's evaluation stack keeps this receiver
    # alive during the tail handoff. A later callvirt must still succeed.
    add("RootedOuter", f"73{ref('.ctor')} 02 28{ref('Tail')} 26 6F{ref('Value')} 2A")
    run("RootedOuter", 4, 7, 0, 1, None)
