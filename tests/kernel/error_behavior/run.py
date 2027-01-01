"""Compare actual Windows .NET and NovaCLR exceptions, arrays and unwind order."""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys
from threading import Timer

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fault_reference import CASES, CELLS, DEPTH, FOLLOW_UP, MAX_UNITS, MODES, TYPES, oracle
from observe import FRAMEWORK, PROFILES, build, compare
from reference import FX, digest, require, write


class Session:
    def __init__(self, host, commands, transcript):
        self.host = host
        self.commands = commands
        self.transcript = transcript
        self.failures = []
        self.count = 0
        self.continuing = True

    def read(self, method, value=None):
        if not self.continuing:
            return None
        given = "-" if value is None else str(value)
        command = f"Faults.Cases {method} {given}\n".encode("ascii")
        self.commands.write(command)
        self.host.stdin.write(command)
        self.host.stdin.flush()
        raw = self.host.stdout.readline()
        self.transcript.write(raw)
        require(raw.endswith(b"\n"), "Incomplete host transcript")
        entry = "Faults.Cases::" + method
        request = dict(entry=entry, argument=value, expected=None)
        # Use the existing parser for the ABI envelope only. Verdict is computed per scenario below.
        event = compare(request, raw.decode("utf-8").rstrip("\r\n"))
        del event["verdict"]
        self.count += 1
        if event["code"]:
            self.continuing = event["disposition"] == 1
            self.failures.append(dict(entry=entry, argument=value, **event))
        else:
            require(event["operation"] == "invoke", "Unexpected success")
        return event["actual"]

    def text(self, name):
        length = self.read(name + "Length")
        if length is None or not -1 <= length <= MAX_UNITS:
            return dict(invalid_length=length)
        if length == -1:
            return None
        data = []
        for index in range(length):
            unit = self.read(name + "Unit", index)
            if unit is None or not 0 <= unit <= 0xFFFF:
                return dict(prefix=data, invalid_unit=unit)
            data.append(unit)
        return data

    def capture(self, value):
        order = self.read("Execute", value)
        record = dict(input=value, order=order)
        if order is not None:
            record["slots"] = [self.read("Snapshot", i) for i in range(DEPTH * CELLS)]
            record["hresult"] = self.read("Status")
            code = self.read("TypeCode")
            record["type_code"] = code
            record["exception"] = TYPES[code][0] if code in TYPES else None
            nature = self.read("HasArgument")
            record["argument_exception"] = nature
            if nature in (0, 1):
                record["parameter"] = self.text("Parameter") if nature else None
            record["message"] = self.text("Message")
        record["follow_up"] = self.read("FollowUp", FOLLOW_UP)
        return record


def invoke(folder, host, image, framework, label, value):
    args = [host, image.name, *framework]
    with (folder / (label + ".in")).open("xb") as commands, \
            (folder / (label + ".tsv")).open("xb") as raw, \
            (folder / (label + ".err")).open("xb") as err, \
            subprocess.Popen(args, cwd=folder, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=err) as proc:
        deadline = Timer(90, proc.kill)
        deadline.start()
        try:
            session = Session(proc, commands, raw)
            actual = session.capture(value)
            proc.stdin.close()
            require(not proc.stdout.read(), "Extra host output")
            require(proc.wait(timeout=5) == 0, "Host failed")
        finally:
            deadline.cancel()
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)
    return actual, session.failures, session.count


def verdict(expected, actual, failures):
    # A subsequent call after a preparation failure must see untouched initial state.
    core = ("input", "order", "slots", "hresult", "type_code", "exception", "follow_up")
    matched = all(key in actual and expected[key] == actual[key] for key in core)
    different = [key for key in expected if key not in actual or expected[key] != actual[key]]
    if failures and actual["order"] is None:
        first = failures[0]
        clean = (first["operation"] == "invoke" and first["phase"] == 8 and first["steps"] == 0 and
                 first["effects"] == 0 and first["health"] == 1 and first["disposition"] == 1 and
                 len(failures) == 1 and actual["follow_up"] == FOLLOW_UP)
        status = "prepare_rejected" if clean else "entry_failed"
    elif failures:
        status = "observation_failed"
    else:
        status = "different" if different else "match"
    return dict(verdict=status, behavior_matched=matched, differences=different)


def observe(folder, prefix, mode, root, reference, framework, profile="default"):
    host = build(folder, prefix, mode, True, profile)
    if "System.Memory.dll" in framework:
        fx = Path(shutil.which("dotnet")).resolve().parent / "shared/Microsoft.NETCore.App" / FX
        shutil.copyfile(fx / "System.Memory.dll", folder / "System.Memory.dll")
        require(digest(folder / "System.Memory.dll") == framework["System.Memory.dll"], "Wrong System.Memory")
    counts = Counter()
    behavior = 0
    log = folder / "events.jsonl"
    with log.open("x", encoding="utf-8") as stream:
        for managed in MODES:
            for case in CASES:
                key = f"{managed}/{case}"
                image = folder / f"{managed}-{case}.dll"
                sha = reference["images"][key]["Cases.dll"]
                shutil.copyfile(root / key / "Cases.dll", image)
                require(digest(image) == sha, "Input DLL changed")
                for index, expected in enumerate(reference["events"][case]):
                    label = f"{managed}-{case}-{index}"
                    actual, failures, n = invoke(folder, host, image, framework, label, expected["input"])
                    result = verdict(expected, actual, failures)
                    event = dict(executor="NovaCLR", configuration=mode, optimization=managed, case=case,
                                 image=image.name, image_sha256=sha, transcript=label + ".tsv", calls=n,
                                 expected=expected, actual=actual, failures=failures, **result)
                    stream.write(json.dumps(event, ensure_ascii=True) + "\n")
                    stream.flush()
                    counts[result["verdict"]] += 1
                    behavior += result["behavior_matched"]
                require(digest(image) == sha, "Input DLL changed after execution")
    require({name: digest(folder / name) for name in framework} == framework, "Framework changed")
    return dict(counts=dict(counts), behavior_matched=behavior, events=digest(log),
                build=digest(folder / "build.json"))


def transcript(folder):
    with (folder / "events.jsonl").open(encoding="utf-8") as stream:
        for line in stream:
            row = json.loads(line)
            del row["configuration"]
            yield row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--debug", required=True, type=Path)
    parser.add_argument("--release", required=True, type=Path)
    parser.add_argument("--observer", choices=("index", "snapshot"), default="index",
                        help="Direct string indexing or a separate System.Memory snapshot observer")
    parser.add_argument("--reuse", type=Path, help="Reuse a checked reference directory and the exact DLLs")
    parser.add_argument("--profile", choices=PROFILES, default="default",
                        help="Host capability profile (default or r9-c2)")
    args = parser.parse_args()
    out = args.output.resolve()
    prefixes = {mode: getattr(args, mode.lower()).resolve() for mode in MODES}
    require(len({digest(p / "lib/novaclr.lib") for p in prefixes.values()}) == len(MODES), "Repeated library")
    out.mkdir(parents=True)
    root = args.reuse.resolve() if args.reuse else out / "reference"
    framework = dict(FRAMEWORK)
    require(len(framework) == 3, "Unexpected observation set")
    if args.observer == "snapshot":
        framework["System.Memory.dll"] = "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b"
    reference = oracle(root, bool(args.reuse), args.observer)
    sha = digest(root / "reference.json")
    results = {}
    for mode in MODES:
        results[mode] = observe(out / mode, prefixes[mode], mode, root, reference, framework, args.profile)
        print(mode, results[mode]["counts"], "behavior", results[mode]["behavior_matched"], flush=True)
    require(digest(root / "reference.json") == sha, "Reference changed")
    parity = list(transcript(out / "Debug")) == list(transcript(out / "Release"))
    count = len(MODES) * sum(map(len, CASES.values()))
    passed = parity and all(r["counts"] == {"match": count} for r in results.values())
    summary = dict(observer=args.observer, reference=sha, framework=framework,
                   culture=reference["culture"],
                   ui_culture=reference["ui_culture"], scenarios_per_configuration=count,
                   parity=parity, passed=passed, results=results)
    if args.profile != "default":
        summary["profile"] = args.profile
    write(out / "summary.json", summary)
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
