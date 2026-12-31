"""Re-read both independently captured Microsoft traces and reject observation drift."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run import CONTEXTS, MODES, require, validate


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    folder = parser.parse_args().reference.resolve()
    expected = json.loads((folder / "reference.json").read_text(encoding="utf-8"))["observations"]
    for mode in MODES:
        text = {key: (folder / mode / f"{key}.out").read_text(encoding="utf-8").splitlines() for key in CONTEXTS}
        require(validate(text) == expected, "source observations changed")
        cases = [
            ("default", "version", 1, "10.0.13"),
            ("default", "entry", 2, "ChangedMarker"),
            ("explicit", "warm", 2, "fr"),
            ("explicit", "satellite", 1, "zz"),
            ("explicit", "entry\tThreadCases\tTransfer\t0", 4, "503"),
            ("script", "culture\tui\t1", 4, "True"),
            ("script", "resource", 2, "via-zh-Hans"),
            ("script", "fill\t-1", 4, "count"),
            ("script", "fill\t1", 5, "1243"),
            ("script", "fill\t1", 6, "7"),
            ("script", "constructed", 2, "80131500"),
            ("script", "constructed", 3, "004"),
            ("data", "restored", 1, "not-restored"),
            ("data", "existing", 1, "0031"),
        ]
        for scenario, prefix, index, new_value in cases:
            data = deepcopy(text)
            lines = data[scenario]
            n = next(i for i, line in enumerate(lines) if line.startswith(prefix + "\t"))
            values = lines[n].split("\t")
            require(values[index] != new_value, "mutation ineffective")
            values[index] = new_value
            lines[n] = "\t".join(values)
            try:
                validate(data)
            except ValueError:
                continue
            raise AssertionError(f"change accepted {prefix} {index}")
        print(mode, len(cases), "observation controls passed")


if __name__ == "__main__":
    main()
