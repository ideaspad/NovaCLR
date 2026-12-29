"""TASK-054 replay publication, real interruption, recovery and negative controls.

Run from the repository root with Python 3.11+ and an unused output directory:
python -B tests/compat/bcl_audit/test_replay_recovery.py --capture CAPTURE --ref REF --runtime FX
    --wrong-patch OLD_FX --reference-pack REF_DLLS --wrong-target OTHER_FX --out NEW
Optional --prior points to an already published verify.py output for this same capture.
The negative controls are the 10.0.10 x64 runtime, 10.0.14 reference pack and
10.0.14 browser-wasm native directory. Files are hashed only. No DLL is loaded.
Exit 0 requires every rejection and byte-identical reviewed reports before and after.
"""
import argparse
from pathlib import Path
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path.cwd()
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
import report
from frozen import BATCHES, EVIDENCE
from paths import require

VERIFY = ROOT / "tests/compat/bcl_audit/verify.py"
# A generic corpus mismatch alone cannot distinguish these three controls.
CONTROLS = {
    "patch": ("System.Private.CoreLib.dll", "76a49f17e83f613bc8a5b55fc98830b764e7838265aacbdbcc8f46707f80a3c9"),
    "reference": ("System.Runtime.dll", "83718200954acb9052d8ff716053bca0fb8f591cacd59d5fe821ae8a19565382"),
    "target": ("System.Private.CoreLib.dll", "90e44338a3c2f707bdee01c000c6ffc9e2cea2d74064648565b933a822d8251f"),
}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def verify(opts):
    out, work = opts.out, opts.capture
    out.mkdir(parents=True)
    phase = report.check_capture(work)
    require(0 <= phase < len(BATCHES), "unreviewed recovery batch")
    expected = EVIDENCE / BATCHES[phase] / "summary.json"
    hashes = json.loads(expected.read_text(encoding="utf-8"))["hashes"]
    hashes["summary.json"] = digest(expected)
    controls = [("patch", opts.wrong_patch), ("reference", opts.reference_pack), ("target", opts.wrong_target)]
    require(len({opts.runtime, *(p for _, p in controls)}) == 4, "provide distinct runtime controls")
    for label, path in controls:
        name, expected_hash = CONTROLS[label]
        require((path / name).is_file() and digest(path / name) == expected_hash, "wrong control for " + label)
    print("batch", BATCHES[phase], "summary", hashes["summary.json"], flush=True)
    env = dict(os.environ, TEMP=str(out), TMP=str(out), TMPDIR=str(out), PYTHONDONTWRITEBYTECODE="1")

    def checked(target):
        folder = target / "report"
        actual = {p.name: digest(p) for p in folder.iterdir()}
        require(actual == hashes, "changed or incomplete report " + str(target))

    def run(label, *, capture=work, runtime=opts.runtime, reject=None, interrupt=False, target=None):
        folder = out / label
        folder.mkdir()
        target = target or folder / "published"
        args = [sys.executable, "-B", VERIFY, "--replay", capture, "--ref", opts.ref,
                "--runtime", runtime, "--out", target]
        log = folder / "verify.log"
        with log.open("wb") as stream, subprocess.Popen(args, stdout=stream, stderr=subprocess.STDOUT,
                                                       env=env) as proc:
            try:
                if interrupt:
                    # Only stop our replay worker after the real report has started writing.
                    # At this point verify.py has already joined its test subprocesses.
                    end = time.monotonic() + 1800
                    while proc.poll() is None and time.monotonic() < end:
                        pending = list(folder.glob("task054-*/*/report/edges.csv"))
                        if pending and pending[0].stat().st_size > 0:
                            proc.terminate()
                            break
                        time.sleep(0.05)
                    else:
                        raise RuntimeError("did not intercept a live report, see " + str(log))
                code = proc.wait(timeout=1800)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
        data = log.read_text(encoding="utf-8", errors="replace")
        if interrupt:
            require(code != 0 and not target.exists() and pending[0].stat().st_size > 0,
                    "interruption did not leave only an isolated partial report")
            print("INTERRUPTED", pending[0].relative_to(out), pending[0].stat().st_size, "bytes", flush=True)
        elif reject:
            require(code != 0 and data.rstrip().endswith("ValueError: " + reject), f"{label}: see {log}")
            require(not target.exists(), "published invalid output " + label)
            print("REJECT", label, reject, flush=True)
        else:
            require(code == 0 and "TASK-054 validated" in data and "REPLAY" in data, str(log))
            checked(target)
            print("VERIFIED", label, len(hashes), "file hashes", flush=True)
        return target

    prior = opts.prior or run("prior")
    checked(prior)
    recovered = run("interrupt", interrupt=True)
    checked(prior)
    for label, path in controls:
        run(label, runtime=path, reject="wrong implementation corpus or target")
        checked(prior)

    # Only copy the six pinned inputs read by check_capture. Never mutate an
    # original or write through a hard link. Require its exact first error.
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        copied = Path(tmp)
        for name in [*report.INPUTS, "priority/managed.tsv"]:
            if (work / name).exists():
                (copied / name).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(work / name, copied / name)
        require(report.check_capture(copied) == phase, "staged capture differs")
        loads = copied / "loads.csv"
        original = loads.read_bytes()
        line = original.splitlines(keepends=True)[1]
        run_bad = line.replace(line.split(b",")[1], b"0" * 64, 1)
        require(run_bad != line, "conflict mutation ineffective")
        loads.write_bytes(original + run_bad)
        run("conflict", capture=copied, reject="wrong capture: loads.csv")
        loads.write_bytes(original)
        sidecar = copied / "priority/managed.tsv"
        if sidecar.exists():
            raw = sidecar.read_bytes()
            first = raw.splitlines()[0].split(b"\t")
            require(first[1] != first[5], "first row must cross images")
            for name, col, replacement in (("source-image", 1, first[5]), ("target-image", 5, first[1])):
                sidecar.write_bytes(raw.replace(first[col], replacement, 1))
                run(name, capture=copied, reject="wrong managed evidence")
            # Use the immediately preceding trace for signed roots. Keep the earlier
            # negative controls unchanged and verify the bytes before claiming a batch mismatch.
            if BATCHES[phase] in ("bcl-scale", "bcl-signed"):
                other, wrong_trace = "bcl-mixed", report.MIXED
            else:
                other, wrong_trace = "bcl-scale", report.SCALE
            shutil.copyfile(EVIDENCE / other / "priority-managed.tsv", sidecar)
            require(digest(sidecar) == wrong_trace["priority/managed.tsv"], "wrong managed control for " + other)
            run("cross-batch", capture=copied, reject="wrong managed evidence")
            sidecar.write_bytes(raw)
        else:
            shutil.copyfile(EVIDENCE / "bcl-mixed/priority-managed.tsv", sidecar)
            require(digest(sidecar) == report.MIXED["priority/managed.tsv"], "wrong unexpected trace control")
            run("unexpected-trace", capture=copied, reject="unexpected or missing managed evidence")
            sidecar.unlink()
        require(report.check_capture(copied) == phase, "restored capture differs")
    checked(prior)
    require(report.check_capture(work) == phase, "original capture changed")
    run("recovery", target=recovered)
    checked(prior)
    print("PASS preserved prior, no invalid publication, recovered the interrupted destination", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("capture", "ref", "runtime", "wrong-patch", "reference-pack", "wrong-target", "out", "prior"):
        parser.add_argument("--" + option, type=lambda value: Path(value).resolve(), required=option != "prior")
    verify(parser.parse_args())

