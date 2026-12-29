"""Select a reviewed snapshot by exact table bytes, never by the caller's directory name."""
import hashlib
import json
from pathlib import Path

EVIDENCE = Path(__file__).resolve().parents[3] / "docs/evidence"
BATCHES = ("bcl-054", "bcl-phase1", "bcl-phase2", "bcl-phase3",
           "bcl-values", "bcl-scale", "bcl-mixed", "bcl-signed")


def reviewed_snapshot(table):
    with table.open("rb") as stream:
        actual = hashlib.file_digest(stream, "sha256").hexdigest()
    # Static tables can be identical across several phases. The adjoining
    # report must agree when present, even for a unique ledger.
    sidecar = table.with_name("summary.json")
    expected = sidecar.read_bytes() if sidecar.exists() else None
    candidates = []
    for folder in BATCHES:
        data = (EVIDENCE / folder / "summary.json").read_bytes()
        if expected is not None and data != expected:
            continue
        summary = json.loads(data)
        if summary["hashes"].get(table.name) == actual:
            candidates.append((EVIDENCE / folder, summary))
    if len(candidates) > 1:
        raise ValueError("ambiguous audit table without reviewed summary: " + table.name)
    if not candidates:
        raise ValueError("unreviewed audit table: " + table.name)
    return candidates[0]


def snapshot(table):
    return reviewed_snapshot(table)[1]
