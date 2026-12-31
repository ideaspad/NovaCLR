"""Offline TEST-050 negative controls, mutating disposable copies only."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import transition as t
from reference import digest, require


def rejects(action, reason):
    try:
        action()
    except ValueError as failure:
        require(reason in str(failure), f"Unexpected failure: {failure}")
        return
    raise AssertionError(f"Accepted mutation: {reason}")


def alter(path, value, action, reason):
    original = path.read_bytes()
    try:
        path.write_bytes(value)
        rejects(action, reason)
    finally:
        path.write_bytes(original)


def classification(rows):
    hit = next(r for r in rows if r["verdict"] == "match")
    denied = next(r for r in rows if r["verdict"] == "rejected")
    missing = next(r for r in rows if r["verdict"] == "control")
    wrong = dict(missing, verdict="wrong_control")
    for left, right, label in (
        (hit, denied, "regressed"), (denied, hit, "new_match"),
        (missing, wrong, "control_regressed"), (wrong, missing, "control_recovered"),
        (wrong, wrong, "control_still_wrong"), (missing, missing, "control_stable"),
        (denied, dict(denied, diagnostic="other"), "rejection_detail_changed"),
        (denied, dict(denied, verdict="exception"), "other_unmatched")):
        require(t.classify(left, right) == label, label)
    for key in ("failure_image", "token", "il", "file", "phase", "effects", "operation", "code"):
        require(t.classify(denied, dict(denied, **{key: None})) == "rejection_moved", key)
    for change in (dict(phase=6), dict(effects=1), dict(health=2), dict(diagnostic=""),
                   dict(failure_image="not-loaded.dll"), dict(il=1 << 32), dict(steps=1)):
        rejects(lambda: t.status(dict(denied, **change), "image-00.dll", t.FIVE), "Invalid failure")
    rejects(lambda: t.status(dict(hit, effects=4), "image-00.dll", t.FIVE), "Invalid success")
    require(not t.equal({"actual": True}, {"actual": 1}), "JSON values")
    rejects(lambda: json.loads('{"code":0,"code":8}', object_pairs_hook=t.unique), "Duplicate JSON key")


def controls(args):
    pin = args.reference_sha256.lower()
    root = args.reference.resolve()
    rejects(lambda: t.reference(root, args.repo, "0" * 64), "Unexpected Microsoft reference")
    images = t.reference(root, args.repo, pin)
    original = args.candidate.resolve()
    rows, data = t.evidence(original, images, pin, None)
    classification(rows["Release"])
    with tempfile.TemporaryDirectory() as temp:
        stage = Path(temp)
        image = next(p for p in images if p.startswith("early/"))
        sheet = stage / image
        sheet.parent.mkdir(parents=True)
        shutil.copyfile((root / image).with_suffix(".tsv"), sheet.with_suffix(".tsv"))
        t.worksheet(sheet, images[image])
        alter(sheet.with_suffix(".tsv"), b"10.0.14\n", lambda: t.worksheet(sheet, images[image]),
              "Microsoft TSV")
        folder = stage / "Release"
        shutil.copytree(original / "Release", folder)
        single = dict(reference=pin, framework=data["framework"], results={"Release": data["results"]["Release"]})
        t.write(stage / "single.json", single)

        def verify():
            return t.evidence(stage, images, pin, "Release")

        verify()
        rejects(lambda: t.evidence(stage, images, pin, None), "diagnostic only")
        wrong = deepcopy(single)
        wrong["framework"] = t.FIVE if len(single["framework"]) == 3 else t.observe.FRAMEWORK
        alter(stage / "single.json", json.dumps(wrong).encode(), verify, "Changed image set")
        for name, reason in (("image-00.in", "Request order"), ("image-00.dll", "Image or stderr"),
                             ("image-00.err", "Image or stderr"), ("host.exe", "Build identity"),
                             ("System.Runtime.dll", "System.Runtime.dll")):
            alter(folder / name, b"changed\n", verify, reason)
        build = folder / "build.json"
        forged = t.read(build)
        forged["command"][7] = "/MDd"
        alter(build, json.dumps(forged).encode(), verify, "build command")
        summary = deepcopy(single)
        summary["results"]["Release"]["counts"]["match"] += 1
        alter(stage / "single.json", json.dumps(summary).encode(), verify, "Summary disagrees")
        log = folder / "observations.jsonl"
        lines = t.lines(log)
        for altered, reason in ((lines[:-1], "Incomplete observation"), (lines[::-1], "JSONL disagrees")):
            alter(log, ("\n".join(altered) + "\n").encode(), verify, reason)
        path = folder / "image-00.tsv"
        lines = t.lines(path)
        fields = lines[0].split("\t")
        require(fields[3] == "0", "Review the positive fixture")
        for field, value, reason in ((3, "+0", "Malformed host"), (4, "123456", "JSONL disagrees"),
                                     (5, "8", "Invalid success")):
            mutated = fields.copy()
            mutated[field] = value
            change = ["\t".join(mutated), *lines[1:]]
            alter(path, ("\n".join(change) + "\n").encode(), verify, reason)
        # Recompute the declared transcript digest too. The raw TSV still wins.
        item = rows["Release"][0]
        modified = dict(item, actual=123456, verdict="mismatch")
        text = "\n".join([json.dumps(modified), *t.lines(log)[1:]]) + "\n"
        log.write_text(text, encoding="utf-8")
        single["results"]["Release"]["observations"] = digest(log)
        (stage / "single.json").write_text(json.dumps(single), encoding="utf-8")
        rejects(verify, "JSONL disagrees")
    print("TEST-050 transition evidence controls passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path, help="Original dual-configuration partial baseline")
    parser.add_argument("--repo", type=Path, default=t.HERE.parents[3])
    parser.add_argument("--reference-sha256", default=t.BASELINE)
    controls(parser.parse_args())
