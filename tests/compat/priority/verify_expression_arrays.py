"""Check Array.Empty<ParameterExpression>() in the six Priority expression callers.

Use verify.py --output to produce Priority.dll and cases.tsv. PASS covers the
Array.Empty<T> and .cctor IL paths, not the execution origin of Expression.*.
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import subprocess


OWNER = "ExpressionsMore32Cases"
METHODS = ("ArrayType", "Blocks", "Bounds", "Controls", "EvaluationOrder", "SkipFilterException")
IMAGES = {
    "Microsoft.VisualBasic.Core": "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d",
    "System.Runtime": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Memory": "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b",
    "System.Text.Encodings.Web": "319eb068c30ae985653a31911086141f5ba26b99e0ce7ff083f455ad42d4c584",
    "System.Text.Json": "ff440fd7d4ae3d5a6d080c1ebaaae7d5f4145ea162ab12bf8931e92b4311f469",
    "System.Threading.Thread": "5e1c4834abd41d88f79872557c69d20502e2d220bde333870e31d1a1eb4eacd2",
    "System.Linq.Expressions": "eb9139d158b544c11b65cd32c6bfbbc2a11bfe5e9ec61ecc94999843afd5cd2c",
}
CORE = IMAGES["System.Private.CoreLib"]
FACTORY = "System.Array::Empty"
INIT = "System.Array+EmptyArray`1::.cctor"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def audit(path, caller):
    counts = Counter()
    for line in path.read_text(encoding="utf-8").splitlines():
        entry, source, method, offset, operand, target, token, name, event = line.split("\t")
        if name not in (FACTORY, INIT):
            continue
        require(target == CORE and event in ("enter", "return"), line)
        if name == FACTORY:
            require(source == caller and token == "060002BC" and operand.startswith("2B"), line)
            counts[entry, event] += 1
        else:
            require(source == CORE and method == "060002BC" and offset == "IL_0000"
                    and operand.startswith("0A"), line)
            counts[INIT, event] += 1
    expected = Counter()
    for event in ("enter", "return"):
        expected[INIT, event] = 1
        for method in METHODS:
            expected[f"{OWNER}::{method}", event] = 10 if method == "Controls" else 5
    require(counts == expected, f"unexpected .NET 10.0.14 factory/initializer counts {counts}")


def verify(hosts, runtime, dll, cases, out):
    out.mkdir(parents=True, exist_ok=False)
    deps = [runtime / (name + ".dll") for name in IMAGES]
    hashes = {path: digest(path) for path in (*deps, dll, cases)}
    require([hashes[p] for p in deps] == list(IMAGES.values()), "wrong framework implementation")
    selected = [row for row in cases.read_bytes().splitlines(keepends=True)
                if row.split(b"\t")[:2] in [[OWNER.encode(), method.encode()] for method in METHODS]]
    require(sorted(row.decode().split("\t")[1] for row in selected) == sorted(METHODS), "incomplete oracle")
    sample = out / "six.tsv"
    sample.write_bytes(b"".join(selected))
    summary = "NovaCLR priority methods=6 rows=30 exceptions=0"
    expected = ["PASS " + "::".join(row.decode().split("\t")[:2]) + " 5" for row in selected] + [summary]
    for label, images in (("missing", deps[:6]), ("full", deps), ("reverse", deps[::-1])):
        for host in ("priority_plain", "bcl_audit_host"):
            key = label + "." + host
            managed = out / (key + ".managed.tsv")
            extra = [out / (key + ".dispatch.tsv"), managed] if host == "bcl_audit_host" else []
            load = [arg for image in images for arg in ("--load", image)]
            proc = subprocess.run([hosts / (host + ".exe"), *load, dll, sample, *extra],
                                  cwd=out, timeout=360, capture_output=True)
            (out / (key + ".out")).write_bytes(proc.stdout)
            (out / (key + ".err")).write_bytes(proc.stderr)
            lines = proc.stdout.decode().splitlines()
            if label == "missing":
                errors = proc.stderr.decode().splitlines()
                require(proc.returncode == 1 and lines == [summary] and len(errors) == 60, key)
                for i, row in enumerate(selected):
                    owner, method, *values = row.decode().strip().split("\t")
                    for j, (x, value) in enumerate(zip((0, 1, -1, -2147483648, 2147483647), values, strict=True)):
                        sentinel = 2147483647 if value == "-2147483648" else -2147483648
                        k = 10 * i + 2 * j
                        require(errors[k] == f"{owner}::{method} input={x} expected={value} actual={sentinel} status=5",
                                errors[k])
                        require(re.fullmatch(r"  invoke: 0x06[0-9A-F]{6} IL_[0-9A-F]{4}: assembly: missing identity "
                                             + re.escape(f"[{dll.name}!{owner}.{method}]"), errors[k + 1]), errors[k + 1])
                if extra:
                    require(not managed.read_bytes(), "unexpected IL before refusal")
            else:
                require(proc.returncode == 0 and lines == expected and not proc.stderr, key + " " + proc.stderr.decode()[:512])
                if extra:
                    audit(managed, hashes[dll])
            print(key, "OK", flush=True)
    require(all(digest(path) == value for path, value in hashes.items()), "input changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "dll", "cases", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    verify(**{key: path.resolve() for key, path in vars(args).items()})
