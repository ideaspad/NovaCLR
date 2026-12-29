"""Replay System.Single and System.Double ClampNative calls with the unmodified Priority fixture."""
from pathlib import Path
import argparse

from priority_replay import CORE_SHA, Migration, require


# Stable names here identify the reference surface. The runtime never uses these MethodDef numbers.
TARGETS = {
    "Single": ("06001E10", "00005E0C", "06001E13", "06001E16"),
    "Double": ("06001288", "00005E0D", "0600128B", "0600128E"),
    "Half": ("06001514", "00005E81", "", ""),
    "NFloat": ("06007DE5", "00005E84", "", ""),
}
CONTROLS = {"Half", "NFloat"}


def declaration(key):
    interop = key == "NFloat"
    assembly = "System.Runtime.InteropServices" if interop else "System.Runtime"
    owner = (assembly if interop else "System") + "." + key
    slot = f"valuetype [{assembly}]{owner}" if key in CONTROLS else key
    token, handler, _, _ = TARGETS[key]
    return {
        "task": "TASK-043" if interop else "TASK-034", "scope": "public",
        "assembly_identity": assembly + ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a",
        "type": owner, "kind": "method", "name": "ClampNative",
        "signature": f"cc=00 arity=0 required=3 ({slot},{slot},{slot})->{slot}",
        "indexed": "1", "module": "System.Private.CoreLib", "tokens": token, "static": "IL",
        "before": "NATIVE", "after": "NATIVE", "handler_ids": "MathScalar/" + handler,
    }


def children(site, visit):
    token, _, high, low = TARGETS[site.key]
    for offset, target, name in (("IL_000D", high, "MaxNative"), ("IL_0013", low, "MinNative")):
        frame = [site.entry, CORE_SHA, token, offset, target, CORE_SHA, target, f"System.{site.key}::{name}"]
        yield frame + ["enter"]
        yield frame + ["return"]


class ClampNative(Migration):
    def __init__(self):
        super().__init__({key: declaration(key) for key in TARGETS}, CONTROLS, lambda _: 5, children)
        require(len(self.sites) == 4, "unexpected ClampNative sites")

    def check(self, before, after):
        counts = self.compare(before[0], after[0], before[1], after[1])
        require(len(after[1]) == len(before[1]) + 60, "unexpected event delta")
        require(len(self.edges(counts)) == 4 and self.edges(counts).total() == 20, "wrong nested calls")
        return counts


def read_pair(folder):
    return tuple((folder/("probe."+name+".tsv")).read_bytes().splitlines(keepends=True)
                 for name in ("dispatch", "managed"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    opts = parser.parse_args()
    migration = ClampNative()
    counts = migration.check(read_pair(opts.before), read_pair(opts.after))
    print("PASS 10 changed calls, 10 retained controls, 20 nested calls and 60 new events")
