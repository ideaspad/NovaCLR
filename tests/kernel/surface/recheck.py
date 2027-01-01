"""Check raw C11 and replay logs, including rejected calls. Optional cross-configuration comparison."""
import argparse
import copy
import csv
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import clients
from clients import digest, host_rows, require, traces
from compare import classification, compare, entry


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def controls(group, row, reference, fx=clients.FX):
    trace = row["trace"]
    call = entry(group, trace, fx)
    for offset, field in ((0, "operand"), (0, "target_token"), (0, "target_image"),
                          (1, "icount"), (1, "id"), (1, "entry"), (1, "il"), (1, "token")):
        changed = copy.deepcopy(trace)
        changed[call["step"] - 1 + offset][field] += 1
        require(entry(group, changed, fx) is None, "spurious entry after mutating " + field)
    require(entry(group, trace[:call["step"]], fx) is None, "missing callee credited")
    x = row["argument"]
    changed = {**row, "result": row["result"] ^ 1}
    require(compare(group, x, reference, changed, fx)[0]["status"] == "DIFFER", "wrong result credited")
    try:
        compare(group, x, reference, {**row, "parity": False}, fx)
    except ValueError:
        pass
    else:
        raise ValueError("wrong replay accepted")
    require(classification([{"status": "MATCH"}, {"status": "REJECTED"}]) == "PARTIAL",
            "partial 64-bit observation credited")


def replay(folder):
    work, clients_dir = folder / "oracle", folder / "clients"
    config = read(clients_dir / "inputs.json")
    profile = config.get("profile", "default")
    require(profile in clients.PROFILES, "unsupported profile")
    if profile == "default":
        require("profile" not in config and "profile" not in read(clients_dir / "summary.json")
                and "profile" not in read(folder / "summary.json"), "unexpected default profile tag")
    else:
        require(read(clients_dir / "summary.json").get("profile") == profile
                and read(folder / "summary.json").get("profile") == profile, "profile metadata drift")
    for name in ("host", "trace"):
        proc = read(clients_dir / f"compile-{name}.process.json")
        cmd = proc.get("command", [])
        require(proc.get("exit") == 0 and isinstance(cmd, list), f"invalid {name} build record")
        require(("/DNOVA_PROFILE_R9_C2" in cmd) == (profile == "r9-c2"),
                f"{name} build flags mismatch profile")
    source_dir = Path(config["source"])
    install_dir = Path(config["install"])
    host_includes = json.loads((clients_dir / "host.includes.json").read_text(encoding="utf-8-sig"))
    host_paths = list(map(Path, host_includes["Data"]["Includes"]))
    require((install_dir / "include/novaclr/api.h") in host_paths, "unexpected public header")
    require(not any(p.is_relative_to(source_dir / "src") for p in host_paths),
            "C11 consumer used private headers")
    fx = tuple(config.get("framework", clients.FX))
    pins = read(work / "pins.json")
    for name in ("Surface.dll", "requests.tsv", "calls.jsonl", "expected.tsv"):
        require(pins[name] == digest(work / name), "oracle drift")
    for name in ("Surface.dll", "requests.tsv"):
        require(pins[name] == digest(clients_dir / name) == config["sha256"][name], "client input drift")
    groups = read(work / "signatures.json")
    references = (work / "expected.tsv").read_text(encoding="utf-8").splitlines()
    planned = [(g, x) for g in groups for x in g["values"]]
    recorded = read(folder / "Surface/runs.json")
    require(len(planned) == len(references) == len(recorded) == config["count"], "denominator drift")
    with (folder / "Surface/events.csv").open(encoding="utf-8", newline="") as stream:
        events = list(csv.DictReader(stream))
    checked = bodies = probes = 0
    for offset in range(0, len(planned), config["batch_size"]):
        stem = f"{offset:06d}"
        host, _ = host_rows(clients_dir / (stem + "-host.log"), offset, expected_images=1 + len(fx))
        trace_rows = traces(clients_dir / (stem + "-trace.log"))
        require(len(host) == min(config["batch_size"], len(planned) - offset), "incomplete shard")
        for row, observed in zip(host, trace_rows, strict=True):
            name, x, status, result, session, trace = observed
            group, argument = planned[checked]
            require((row["method"], row["argument"], row["status"], row["session"]) ==
                    (name, x, status, session) and (status or row["result"] == result), "observer drift")
            row.update(trace=trace, parity=True)
            actual, call = compare(group, argument, references[checked], row, fx)
            actual["row"] = checked
            require(actual == recorded[checked], "changed run")
            if call:
                event = events[bodies]
                raw = folder / "Surface/blobs" / event["raw"]
                require(digest(raw) == event["raw"] and event["case_id"] == actual["case_id"],
                        "changed event")
                receipt = read(raw)
                require(receipt["trace"] == trace and receipt["run"] == actual, "changed trace")
                bodies += 1
                if probes == 0:
                    controls(group, row, references[checked], fx)
                    probes = 12
            checked += 1
    require(probes and bodies == len(events), "missing or extra body rows")
    print(config["config"], "calls", checked, "entries", bodies, "negative controls", probes)
    return recorded


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("other", type=Path, nargs="?")
    args = parser.parse_args()
    result = replay(args.run)
    if args.other:
        for name in ("oracle/Surface.dll", "oracle/signatures.json", "oracle/expected.tsv"):
            require(digest(args.run / name) == digest(args.other / name), "different corpus")
        require(read(args.run / "clients/inputs.json").get("profile", "default") ==
                read(args.other / "clients/inputs.json").get("profile", "default"), "different profile")
        require(result == replay(args.other), "per-request result, provenance or failure mismatch")
        print("Equal observations including failure snapshots")


if __name__ == "__main__":
    main()
