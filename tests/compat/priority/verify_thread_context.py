"""Check Thread facade resolution for the existing Priority context/lock methods.

Run with --fixture DIR pointing to an unmodified Priority.dll and cases.tsv.
--cases may identify an earlier subset of that same oracle.
"""
import argparse
from collections import Counter
import os
from pathlib import Path
import subprocess
import sys

from verify import framework_inputs, image_digest, traces

METHODS = ("ContextLockCases::RunAndRestore", "ContextLockCases::Send")
THREAD = "System.Threading.Thread.dll"


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "fixture", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--cases", type=Path)
    parser.add_argument("--dependency", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    hosts = args.hosts.resolve()
    dll = args.fixture.resolve() / "Priority.dll"
    reference = dll.with_name("cases.tsv")
    deps = framework_inputs(args.dependency)
    thread = next(p for p in deps if p.name == THREAD)
    core = next(p for p in deps if p.name == "System.Private.CoreLib.dll")
    legacy = deps[:6]
    require(thread not in legacy, "wrong legacy dependency order")

    def select(path):
        pairs = [(line.split("\t"), line) for line in path.read_text(encoding="utf-8-sig").splitlines()]
        rows = [("::".join(fields[:2]), line) for fields, line in pairs if "::".join(fields[:2]) in METHODS]
        require(len(rows) == len(METHODS) and set(dict(rows)) == set(METHODS), "missing or duplicated method")
        return dict(rows)

    cases = args.cases or reference
    rows = select(cases)
    require(rows == select(reference), "cases do not match original reference")
    tsv = out / "context.tsv"
    tsv.write_text("".join(rows[name] + "\n" for name in METHODS), encoding="utf-8", newline="\n")
    expected = [f"PASS {name} 5" for name in METHODS] + ["NovaCLR priority methods=2 rows=10 exceptions=0"]
    images = [dll, reference, cases, tsv, *deps]
    binaries = [hosts / (name + ".exe") for name in ("priority_plain", "compat_priority", "bcl_audit_host")]
    pins = {p: image_digest(p) for p in (*images, *binaries)}
    (out / "inputs.sha256").write_text(
        "".join(f"{pin}  {path}\n" for path, pin in pins.items()), encoding="utf-8")
    env = dict(os.environ, TMP=str(out), TEMP=str(out))

    def check(label, ordered, rejected=False):
        work = out / label
        work.mkdir()
        for exe in binaries:
            audit = exe.stem == "bcl_audit_host"
            traced = exe.stem == "compat_priority"
            command = [exe, *(["--trace-images"] if traced else [])]
            command.extend(arg for dep in ordered for arg in ("--load", dep))
            command.extend([dll, tsv])
            if traced:
                command.append(work / "raw-images.tsv")
            if audit:
                command.extend([work / "dispatch.tsv", work / "managed.tsv"])
            result = subprocess.run(command, cwd=work, capture_output=True, env=env, timeout=600)
            (work / (exe.stem + ".out")).write_bytes(result.stdout)
            (work / (exe.stem + ".err")).write_bytes(result.stderr)
            lines = result.stdout.decode().splitlines()
            if rejected:
                errors = result.stderr.decode().splitlines()
                require(result.returncode == 1 and not any(l.startswith("PASS ") for l in lines), label)
                require(len(errors) == 20 and all(l.endswith("status=5") for l in errors[::2]), errors)
                require(all("assembly: missing identity" in l for l in errors[1::2]), errors)
                for filename in ("raw-images.tsv", "managed.tsv", "dispatch.tsv"):
                    path = work / filename
                    require(not path.exists() or not path.stat().st_size, "execution before refusal")
            else:
                require(result.returncode == 0 and not result.stderr and lines == expected, (label, exe, lines))
        if not rejected:
            traces(work, set(METHODS), pins[dll], {pins[path] for path in ordered})
            sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
            from linked_events import parse_events
            sys.path.pop(0)
            events = [line.split("\t") for line in (work / "managed.tsv").read_text().splitlines()]
            list(parse_events(events))
            for token, method in (("06003EA9", "get_CurrentThread"), ("06003E64", "get_ManagedThreadId")):
                hits = Counter((row[0], row[-1]) for row in events
                               if row[1] == pins[dll] and row[5:8] == [
                                   pins[core], token, "System.Threading.Thread::" + method])
                require(hits == {(name, kind): 10 for name in METHODS for kind in ("enter", "return")}, hits)
        print(label, "refused before execution" if rejected else "10/10 and CoreLib IL verified", flush=True)

    check("six", legacy, rejected=True)
    check("thread-only-addition", [*legacy, thread])
    check("all-without-thread", [p for p in deps if p != thread], rejected=True)
    check("all", deps)
    check("reverse", list(reversed(deps)))
    for name in ("raw-images.tsv", "managed.tsv", "dispatch.tsv"):
        require((out / "all" / name).read_bytes() == (out / "reverse" / name).read_bytes(), name)
    require(all(image_digest(p) == pin for p, pin in pins.items()), "input changed")


if __name__ == "__main__":
    main()
