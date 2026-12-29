"""Check a generic_targets.py result and reject changes to the interface map."""
import argparse
import json
from pathlib import Path

from generic_targets import crosscheck, digest, require


def verify(folder):
    source = folder / "capture/contexts.json"
    actual = json.loads(source.read_bytes())
    result = json.loads((folder / "targets.json").read_bytes())
    require(result["contexts_sha256"] == digest(source), "stale reference output")
    reference = [r["reference_definition"] for r in result["contexts"]]
    check = crosscheck(actual, reference)
    require(all(result[k] == v for k, v in check.items()), "mismatched reference and native evidence")
    require(result["reference_method_defs"] == 105, "definition count drift")
    kinds, examples = {}, set()
    for record in check["contexts"]:
        source = record["observed_native"]
        target = record["reference_definition"]
        key = (target["slot"], tuple(source["type_arguments"]), tuple(source["method_arguments"]))
        kinds[key] = target["is_static"], target["default_body"]
        examples.add((source["name"], target["receiver"], target["argument_index"], target["target"]))
    require(len(kinds) == 128 and sum(s for s, _ in kinds.values()) == 98 and
            sum(d for _, d in kinds.values()) == 40, "wrong interface partition")
    # Opposite argument order, explicit operator and default instance body.
    require({("ConvertToIntegerNative", "System.Single", 1, "06001DDB"),
             ("op_CheckedAddition", "System.Int32", 0, "0600167F"),
             ("WriteBigEndian", "System.Int32", 0, "0600320D")} <= examples, "missing mapped example")
    changes = [dict(module="Other"), dict(mvid="00000000-0000-0000-0000-000000000000"),
               dict(slot="0600322B"), dict(receiver="System.Single"), dict(argument_index=-1),
               dict(target="06001253"), dict(il_bytes=0), dict(il_sha256="0" * 64)]
    mutated = [[reference[0] | change, *reference[1:]] for change in changes]
    mutated.extend([reference[:-1], [reference[1], reference[0], *reference[2:]]])
    for rows in mutated:
        try:
            crosscheck(actual, rows)
        except ValueError:
            continue
        raise AssertionError("accepted altered reference")
    print("Reference definitions verified, rejected", len(mutated), "altered or partial maps")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    verify(parser.parse_args().folder)
