"""Exercise full member inventory, synthetic evidence joins and refusal on an isolated copy."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gaps import EVENTS, EXTRA, KEY, MEMBERS, PIN, digest, read, require, rows, write_csv  # noqa: E402


def verify(work, root):
    def attempt(label, code, diagnostic, *arguments):
        destination = work / label
        result = subprocess.run([sys.executable, "-B", str(Path(__file__).with_name("gaps.py")),
                                 "--inventory", root, "--out", destination, *arguments],
                                capture_output=True, text=True, timeout=90)
        require(result.returncode == code and diagnostic in result.stdout + result.stderr,
                f"{label}: {result.stdout} {result.stderr}")
        require((code == 3) == destination.exists(), f"{label}: incorrect output publication")

    require(digest(root / "summary.json") == PIN, "source inventory does not match pin")
    attempt("empty", 3, "NOT_RUN")
    require(read(work / "empty/gaps.json")["states"] == {"NOT_RUN": 54602}, "wrong denominator")
    first = next(rows(root / "members.csv", MEMBERS))
    key = tuple(first[field] for field in KEY)
    extra = work / "extra.csv"
    write_csv(extra, EXTRA, [(*key, "additional")])
    attempt("duplicate", 1, "duplicate member", "--extra", extra)
    write_csv(work / "new.csv", EXTRA, [(*key[:3], "Synthetic", key[4], "additional")])
    attempt("appended", 3, "Members 54603", "--extra", work / "new.csv")

    # Use no real candidate or app to avoid confusing a test of the evidence reader with a VM run.
    (work / "include/novaclr").mkdir(parents=True)
    (work / "lib").mkdir()
    (work / "blobs").mkdir()
    for name in ("include/novaclr/api.h", "lib/novaclr.lib", "app", "raw"):
        (work / name).write_bytes(("synthetic " + name).encode())
    raw = digest(work / "raw")
    shutil.copyfile(work / "raw", work / "blobs" / raw)
    summary = read(root / "summary.json")
    identity = (digest(work / "lib/novaclr.lib"), digest(work / "include/novaclr/api.h"),
                digest(work / "app"), summary["implementation_sha256"])
    location = (summary["corelib_sha256"], "06000001", "fixture", raw)
    events = work / "events.csv"
    args = ("--events", events, "--application", work / "app", "--install", work)
    row = (first["case_id"], "NovaCLR", "win-x64", *identity, "interp")
    write_csv(events, EVENTS, [(*row, "original_il", *location), (*row, "vm_service", *location)])
    attempt("mixed", 3, "REVIEW_REQUIRED", *args)
    require(read(work / "mixed/gaps.json")["states"] == {"NOT_RUN": 54601, "REVIEW_REQUIRED": 1},
            "multiple reported routes to one member must not increase the denominator")
    write_csv(work / "foreign.csv", EVENTS, [(row[0], "CoreCLR", *row[2:], "original_il", *location)])
    attempt("foreign", 1, "foreign runtime", "--events", work / "foreign.csv", *args[2:])
    (work / "blobs" / raw).write_bytes(b"changed")
    attempt("changed", 1, "bad trace", *args)
    shutil.copyfile(work / "raw", work / "blobs" / raw)
    attempt("repaired", 3, "REVIEW_REQUIRED", *args)
    require(digest(work / "mixed/gaps.csv") == digest(work / "repaired/gaps.csv"), "recovery drift")
    (root / "members.csv").write_bytes(b"truncated")
    attempt("truncated", 1, "changed inventory")
    print("Inventory checks OK. All injected captures are synthetic.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inventory", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        copy = Path(tmp) / "inventory"
        shutil.copytree(args.inventory, copy)
        verify(Path(tmp), copy)
