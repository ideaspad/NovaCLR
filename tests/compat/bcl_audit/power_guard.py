"""Check guarded POPCNT branches using private copies of the pinned CoreLib.

Run --fixture OUTPUT_OF_FLOAT_POWERS --hosts REMOVED_HOSTS --runtime FX --out FRESH.
Only NovaCLR opens a mutated image. Each image is discarded after both hosts run.
"""
import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from float_powers import expected, read_fixture
from migration import require
from scalar_cases import framework


# Exact BitOperations.PopCount bodies in the digest-pinned .NET 10.0.14 image.
IL = {
    "Single": bytes.fromhex("28417800062C070228427800062A162C000228142D00062A"),
    "Double": bytes.fromhex("28437800062C08022844780006692A162C000228152D00062A"),
}


def changed(code, mutation):
    require(code[5] == 0x2C and code[7] == 2, "unrecognized capability guard")
    result = bytearray(code)
    if mutation == "inverted":
        result[5] = 0x2D  # brtrue.s must never be treated as brfalse.s
    elif mutation == "entry":
        # A second, otherwise valid edge into the guarded block would let
        # the program execute a path the VM assumed had no external entry.
        branch = code.index(b"\x16\x2c\x00") + 1
        result[branch + 1] = (7 - (branch + 2)) & 0xff
    else:
        raise ValueError("unknown negative control")
    return bytes(result)


def verify(hosts, runtime, fixture, out):
    facade, core = framework(runtime)
    dlls, rows, sites = read_fixture(fixture)
    original = core.read_bytes()
    require(digest(core) == CORE, "wrong platform image")
    out.mkdir(parents=True)
    for kind, code in IL.items():
        require(original.count(code) == 1, "wrong software fallback body")
        key = "Direct_" + kind + "_0"
        selected = {key: rows[key]}
        for mutation in ("inverted", "entry", "restored"):
            label = kind + "-" + mutation
            reject = mutation != "restored"
            route = "reject" if reject else "managed"
            with TemporaryDirectory(dir=out) as folder:
                module = core
                if reject:
                    module = Path(folder) / core.name
                    module.write_bytes(original.replace(code, changed(code, mutation)))
                actual, dispatch, log = invoke(hosts, out, label, [facade, module], dlls[0], selected)
            require([actual[key, x] for x in INPUTS] == answers(key, rows[key], route), label + " result")
            wanted, events = expected(selected, sites, [digest(path) for path in dlls], route)
            require(dispatch == wanted and [line.split("\t") for line in log.read_text().splitlines()] == events,
                    label + " unexpected execution")
            print("PASS", label, len(actual), "rows", len(events), "events", flush=True)
    require(digest(core) == CORE, "platform image changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "fixture", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.fixture, args.out)
