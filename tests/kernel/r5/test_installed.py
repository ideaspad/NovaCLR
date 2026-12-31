"""Evidence-only controls for a prior installed.py run. No candidate is launched."""
import argparse
import json
from pathlib import Path
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from installed import FRAMEWORK, check, check_managed, pair, sha, verify_service


def rejects(name, action):
    try:
        action()
    except ValueError:
        print("rejected", name)
        return
    raise ValueError("accepted changed evidence: " + name)


def service_controls(root):
    reference = [dict(method="CopyReference", input=x, result=y) for x, y in (("37", "44"), ("-5", "2"))]
    name = "PollGc-omitted"
    out = root / (name + ".stdout")
    err = root / (name + ".stderr")
    log = ("status=8 stage=8 effects=0 token=0600036d il=0000007a file=ffffffff steps=0\n"
           "Required CoreLib intrinsic is not bound\n")
    out.write_text("method,input,result\n", encoding="utf-8")
    err.write_text(log, encoding="utf-8")

    def audit():
        verify_service(root, name, reference)

    audit()
    err.write_text(log.replace("effects=0", "effects=1"), encoding="utf-8")
    rejects("side effect", audit)
    err.write_text(log, encoding="utf-8")
    out.write_text("method,input,result\nCopyReference,37,44\n", encoding="utf-8")
    rejects("partial result", audit)


def test_evidence(root, dn):
    source = root / "joint"
    baseline = json.loads((root / "installed.json").read_text(encoding="utf-8"))
    for cfg in ("Release", "Debug"):
        check(sha(source / f"commands-{cfg}.jsonl") == baseline["commands"][cfg], "Journal drift")
    with tempfile.TemporaryDirectory() as directory:
        folder = Path(directory)
        service_controls(folder)
        obs = folder / "obs"
        shutil.copytree(root / "obs", obs)
        table = obs / "rows.csv"
        journal = obs / "commands.jsonl"
        check(sha(table) == baseline["rows"] and sha(journal) == baseline["replay"], "Replay drift")

        def replay():
            return pair.verify_replay(source, obs, dn)

        check(replay() == baseline["mismatches"], "Mismatch count")
        check_managed(source, obs)
        path = obs / "managed.json"
        data = json.loads(path.read_text(encoding="utf-8"))
        del data["all"][next(iter(FRAMEWORK))]
        path.write_text(json.dumps(data), encoding="utf-8")
        rejects("framework removed", lambda: check_managed(source, obs))
        rows = table.read_bytes()
        table.write_bytes(b"\n".join(rows.splitlines()[:-1]))
        rejects("missing result", replay)
        table.write_bytes(rows)
        raw = journal.read_bytes()
        commands = raw.splitlines()
        journal.write_bytes(b"\n".join(commands[:-1] + commands[:1]))
        rejects("duplicate command", replay)
        journal.write_bytes(raw)
        prefix = pair.read_csv(table)[0]["prefix"]
        sample = obs / (prefix + ".stdout")
        sample.write_bytes(sample.read_bytes() + b"?")
        rejects("output replaced", replay)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("out", "dotnet"):
        parser.add_argument("--" + option, type=lambda value: Path(value).resolve(), required=True)
    options = parser.parse_args()
    test_evidence(options.out, options.dotnet)
