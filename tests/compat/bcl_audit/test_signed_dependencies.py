"""Negative controls for signed_dependencies.py. Mutate isolated copies only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import shutil

from signed_dependencies import (HOSTS, select, reference, diagnose, first_errors,
                                 check_traces, require)


def test(capture, removed, out):
    out.mkdir(parents=True)
    cases, visits, sites, prior = select(capture, out)
    traces = reference(capture, cases, sites)
    counter = 0
    with TemporaryDirectory(dir=out) as tmp:
        tmp = Path(tmp)
        for mode in ("none", "pair"):
            for f in removed.glob(mode + ".*"):
                shutil.copyfile(f, tmp / f.name)

        def check(mode):
            failed = mode == "none"
            passed, rows = diagnose(tmp, mode, cases, sites, prior, [int(failed)] * len(HOSTS))
            require(len(passed) == (0 if failed else len(cases)), "wrong pass count")
            if failed:
                first_errors(rows, False)
            check_traces(tmp, mode, passed, True, traces, visits, sites)

        def alter(mode, pattern, edit, name, reason):
            nonlocal counter
            originals = {f: f.read_bytes() for f in tmp.glob(mode + "." + pattern)}
            require(originals, name + " missing source")
            try:
                for path, original in originals.items():
                    modified = edit(original)
                    require(modified != original, name + " not changed")
                    path.write_bytes(modified)
                try:
                    check(mode)
                except ValueError as error:
                    require(reason in str(error), f"{name} wrong rejection {error}")
                    print("REJECT", name, reason)
                    counter += 1
                else:
                    raise ValueError("accepted " + name)
            finally:
                for path, original in originals.items():
                    path.write_bytes(original)

        def change(before, after, count=1):
            return lambda data: data.replace(before, after, count)

        check("none")
        check("pair")
        alter("none", "*.stderr", change(b"actual=-2147483648", b"actual=0"), "overwritten sentinel", "wrong rejection")
        alter("none", "*.stderr", change(b"status=5", b"status=6"), "wrong status", "wrong rejection")
        alter("none", "*.stderr", change(b"IL_0034", b"IL_7FFF"), "bad location", "unattributed refusal")
        alter("none", "*.stderr", change(b"IL_0034", b"IL_0042", 5), "other legal site", "changed per-root rejection")
        alter("none", "*.stderr", change(b"unsupported IL opcode", b"unsupported MemberRef call", 5),
              "masked scalar rejection", "changed per-root rejection")
        alter("none", "*.stderr", change(b"unbound external method", b"assembly: ambiguous identity"),
              "duplicate reported on empty load", "unattributed refusal")
        alter("none", "*.stderr", change(b"Priority.dll!", b"Other.dll!"), "wrong image", "invoke:")
        alter("none", "priority_plain.stderr", lambda data: data[:20], "host disagreement", "changed host output")
        alter("none", "dispatch.tsv", lambda _: (tmp/"pair.dispatch.tsv").read_bytes().splitlines(True)[0],
              "dispatch before refusal", "dispatch outside")
        alter("none", "managed.tsv", lambda _: (tmp/"pair.managed.tsv").read_bytes().splitlines(True)[0],
              "managed before refusal", "managed frame for rejected")
        alter("pair", "dispatch.tsv", change(b"IL_0034\t20000\t06000D49", b"IL_0034\t100A3\t0000003A"),
              "resurrect native", "dispatch outside")
        alter("pair", "dispatch.tsv", lambda data: data + data.splitlines(True)[0], "extra site", "dispatch outside")
        alter("pair", "managed.tsv", change(b"\t06000D49\tSystem.BitConverter::DoubleToInt64Bits\tenter",
                                           b"\t06000D4B\tSystem.BitConverter::DoubleToInt64Bits\tenter"),
              "wrong root", "wrong entry")
        alter("pair", "managed.tsv", change(b"\t2B000235\t", b"\t2B000237\t"), "wrong bitcast", "wrong nested frame")
        alter("pair", "managed.tsv", change(b"\tservice", b"\treturn"), "service as return", "wrong nested frame")
        alter("pair", "managed.tsv", change(b"\treturn", b"\tunwind"), "return as unwind", "wrong nested frame")

        def reverse_first(data):
            lines = data.splitlines(keepends=True)
            return b"".join(lines[3:6] + lines[:3] + lines[6:])
        alter("pair", "managed.tsv", reverse_first, "swapped signed events", "changed event order")
        check("none")
        check("pair")
    require(counter == 17, "incomplete negative checks")
    print("PASS", counter, "rejections and restore")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for arg in ("priority", "removed", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    opts = parser.parse_args()
    test(opts.priority, opts.removed, opts.out)

