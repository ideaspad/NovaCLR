"""Reproduce .NET-only cache and resolution order observations in separate processes."""

import argparse
from pathlib import Path
import shutil
import tempfile

from verify import build, run
from versions import HIGH, PAYLOAD, display


def check(work):
    image = build(work / "high", PAYLOAD, "public static class Marker { }\n", bytes([42]), version=HIGH)
    source = Path(__file__).with_name("ResolverReference.cs").read_text(encoding="utf-8")
    oracle = build(work / "caller", "ResolverReference", source)
    command = ("dotnet", "--fx-version", "10.0.14", oracle)
    actual = []
    expected = []
    # Use an independent process for each history. A miss on Default can
    # affect newly created custom contexts until the process terminates.
    histories = (
        "clean-simple", "own-simple", "peer-simple", "default-simple",
        "own-full", "peer-full", "default-full", "own-lower", "own-upper",
        "own-lowerFull", "own-higher",
    )
    for destination in ("own", "default"):
        for history in histories:
            mode = destination + "-" + history
            actual.extend(run(work, *command, mode, image))
            before, text = history.split("-")
            first = "-" if before == "clean" else "missing"
            missed = before != "clean" and text in ("simple", "lower", "upper")
            for requester in ("own", "old", "fresh", "Default"):
                if destination == "own" and requester != "own":
                    pattern = "mmmmmmm"
                elif missed and (destination == "default" or before == "own"):
                    pattern = "mmmhhmm"
                else:
                    pattern = "hhhhhmh"
                expected.append("\t".join([mode, first, requester, pattern]))

    for mode, pattern in (("supply-exact", "hhmmhh"), ("supply-lower", "mhhmhm"),
                          ("supply-upper", "mhmhhm"), ("supply-lowerFull", "hhhhhh")):
        actual.extend(run(work, *command, mode, image))
        expected.append("\t".join([mode, "1", pattern]))

    actual.extend(run(work, *command, "cache", image))
    framework = "System.Console, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
    entry = "ResolverReference, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null"
    external = ["hit1", "hit2", "hit3", "missing3"]
    for role in ("same", "collectible", "fixed", "default"):
        results = ["hit1"] * 4 if role == "same" else external
        for source, identity in (("unsigned", display(HIGH)), ("signed", framework)):
            expected.append("\t".join([source, role, identity, *results]))
    expected.append("\t".join(["entry", "default", entry, *external]))

    raw = work / "resolver-reference.tsv"
    raw.write_text("\n".join(actual) + "\n", encoding="utf-8", newline="\n")
    if actual != expected:
        raise ValueError(f"unexpected .NET resolver results in {raw}")
    if raw.read_text(encoding="utf-8") != Path(__file__).with_name(raw.name).read_text(encoding="utf-8"):
        raise ValueError(f"different from recorded .NET resolver reference: {raw}")
    print("Microsoft .NET 10.0.14 only: order=88 supply=4 providers=9")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="new directory for assemblies and raw results")
    options = parser.parse_args()
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-resolver-reference-")).resolve()
    try:
        check(directory)
    except BaseException:
        print("Retained inputs:", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
