"""Exercise both frozen .NET references and prevent partial results from counting as matches."""
import argparse
from copy import deepcopy
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fault_reference import CASES, FOLLOW_UP, expected, oracle, units
from reference import require
from run import verdict


def invalid(fn, *args):
    try:
        fn(*args)
    except ValueError:
        return
    raise AssertionError(f"Expected rejection from {fn.__name__}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("index", type=Path)
    parser.add_argument("snapshot", type=Path)
    args = parser.parse_args()
    first = oracle(args.index, True, "index")
    second = oracle(args.snapshot, True, "snapshot")
    for key in ("culture", "ui_culture", "events"):
        require(first[key] == second[key], key)
    require(all(data["Cases.dll"] != second["images"][name]["Cases.dll"]
                for name, data in first["images"].items()), "Unchanged observer")
    invalid(oracle, args.index, True, "snapshot")
    invalid(oracle, args.snapshot, True, "index")
    for data in ("004", "D800ZZZZ", "0" * 16388):
        invalid(units, data)
    require(units("-") is None and units("") == [] and units("D8000000DC00") == [55296, 0, 56320], "Units")

    source = args.index / "Release/PARTIAL/reference.out"
    row = source.read_text(encoding="utf-8").splitlines()[1].split("\t")
    for pos, changed in [(1, "1243567"), (2, "System.Exception"), (3, "1"), (4, "0"),
                         (5, ""), (6, "-"), (7, ",".join(["1"] * 35)), (8, "29")]:
        modified = row.copy()
        modified[pos] = changed
        invalid(expected, "PARTIAL", CASES["PARTIAL"][0], "\t".join(modified))

    observed = first["events"]["CUSTOM"][0]
    require(verdict(observed, observed, [])["verdict"] == "match", "Valid observation")
    for field in observed:
        damaged = deepcopy(observed)
        del damaged[field]
        require(verdict(observed, damaged, [])["verdict"] == "different", field)
    for field, index in (("slots", 7), ("message", 3)):
        damaged = deepcopy(observed)
        damaged[field][index] ^= 1
        result = verdict(observed, damaged, [])
        require(result["verdict"] == "different" and result["behavior_matched"] == (field == "message"), field)
    error = dict(operation="invoke", phase=8, steps=0, effects=0, health=1, disposition=1)
    require(verdict(observed, observed, [error])["verdict"] == "observation_failed", "Late failure")
    failed = dict(order=None, follow_up=FOLLOW_UP)
    require(verdict(observed, failed, [error])["verdict"] == "prepare_rejected", "Missing entry")
    for field in ("phase", "steps", "effects", "health", "disposition"):
        bad = dict(error)
        bad[field] += 1
        require(verdict(observed, failed, [bad])["verdict"] == "entry_failed", field)
    failed["follow_up"] += 1
    require(verdict(observed, failed, [error])["verdict"] == "entry_failed", "Leaked side effect")
    print("Two independent observers agree. Reference and verdict controls passed.")


if __name__ == "__main__":
    main()
