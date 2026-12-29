"""Run a C11 client against the same C# 14 DLL as the independent oracle."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
ORACLE = HERE.parent / "csharp14"
BASELINE = HERE / "baseline.tsv"
FIRST_ERROR = re.compile(
    r"invoke: (0x06[0-9A-F]{6}) (IL_[0-9A-F]{4,8}): (.+) "
    r"\[CSharp14\.dll!Language14\.([A-Za-z0-9_]+)\]"
)


def rows(text):
    result = {}
    for line in text.splitlines():
        name, *fields = line.split("\t")
        if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name) or name in result:
            raise ValueError(f"invalid or duplicate method {name!r}")
        result[name] = fields
    if not result:
        raise ValueError("empty method list")
    return result


def read_inputs(reference, image_hash):
    expected = rows((ORACLE / "expected.tsv").read_text(encoding="utf-8"))
    actual = rows((reference / "cases.tsv").read_text(encoding="utf-8"))
    baseline = rows(BASELINE.read_text(encoding="utf-8"))
    if expected != actual or expected.keys() != baseline.keys():
        raise ValueError("oracle, cases.tsv and baseline disagree")
    for name, fields in expected.items():
        if (len(fields) != 1 or not re.fullmatch(r"0|-?[1-9][0-9]*", fields[0])
                or not -(2**31) <= int(fields[0]) < 2**31):
            raise ValueError(f"{name}: expected a single i32")
        policy = baseline[name]
        if policy != ["pass"] and (len(policy) != 2 or
                not re.fullmatch(r"IL_[0-9A-F]{4,8}", policy[0]) or not policy[1]):
            raise ValueError(f"{name}: invalid baseline")
    oracle = json.loads((reference / "reference.json").read_text(encoding="utf-8"))
    if (oracle["sha256"].lower() != image_hash or oracle["executor"] != "Microsoft .NET"
            or oracle["results"] != {key: int(value) for key, (value,) in expected.items()}):
        raise ValueError("reference does not match the DLL or the independently expected results")
    tokens = {}
    for method in oracle["methods"]:
        match = re.fullmatch(r"Int32 ([A-Za-z_][A-Za-z0-9_]*)\(\)", method["method"])
        if method["type"] != "Language14" or not match or match[1] not in expected:
            continue
        token = method["token"]
        if match[1] in tokens or type(token) is not int or not 0x06000000 < token <= 0x06ffffff:
            raise ValueError(f"invalid method identity for {match[1]}")
        tokens[match[1]] = f"0x{token:08X}"
    if tokens.keys() != expected.keys() or len(set(tokens.values())) != len(expected):
        raise ValueError("missing or duplicate entry tokens in reference")
    return expected, baseline, tokens


def classify(name, expected, policy, token, result):
    stage, status, value, diagnostic = result
    if stage == "invoke" and status == "0" and not diagnostic:
        if value != expected:
            return "wrong-result"
        return "passed" if policy == ["pass"] else "new-pass"
    if policy == ["pass"]:
        return "regression"
    # Match the token against this exact DLL, never a previous build.
    error = FIRST_ERROR.fullmatch(diagnostic)
    if (stage == "invoke" and status == "5" and not value and error
            and error[1] == token and error[4] == name
            and [error[2], error[3]] == policy):
        return "known-rejection"
    return "unexpected-rejection"


def compare(expected, baseline, tokens, output, strict):
    observed = rows(output)
    if list(observed) != list(expected):
        raise ValueError("missing, reordered or extra host output")
    counts = Counter()
    matrix = ["method\treference_token\texpected\tstage\tstatus\tactual\toutcome\tdiagnostic"]
    for name, (value,) in expected.items():
        fields = observed[name]
        outcome = classify(name, value, baseline[name], tokens[name], fields)
        counts[outcome] += 1
        matrix.append("\t".join([name, tokens[name], value, *fields[:3], outcome, fields[3]]))
    allowed = {"passed", "new-pass"}
    if not strict:
        allowed.add("known-rejection")
    return "\n".join(matrix) + "\n", counts, set(counts) <= allowed


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def revision():
    try:
        return subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=HERE, text=True,
            stderr=subprocess.DEVNULL, timeout=10,
        ).strip()
    except (OSError, subprocess.SubprocessError):
        return None


def run(args):
    host = args.host.resolve(strict=True)
    out = args.output.resolve()
    if args.new_run:
        out.mkdir(parents=True, exist_ok=True)
        out = Path(tempfile.mkdtemp(prefix="language-", dir=out))
    else:
        out.mkdir(parents=True)
    print(f"TASK-014 output {out}", flush=True)
    if args.reference:
        reference = args.reference.resolve(strict=True)
    else:
        reference = out / "oracle"
        subprocess.run([sys.executable, "-B", ORACLE / "verify.py", reference],
                       check=True, timeout=480)
    image = reference / "CSharp14.dll"
    image_hash = digest(image)
    expected, baseline, tokens = read_inputs(reference, image_hash)
    evidence = {
        "subject": "NovaCLR public C ABI v1", "backend": "interpreter",
        "git_head": revision(), "host_sha256": digest(host), "image_sha256": image_hash,
        "reference_sha256": digest(reference / "reference.json"),
        "cases_sha256": digest(reference / "cases.tsv"), "baseline_sha256": digest(BASELINE),
        "strict": args.strict, "cases": len(expected),
    }
    raw = out / "host.tsv"
    with raw.open("xb") as stream:
        subprocess.run([host, image, *expected], cwd=out, stdout=stream, check=True, timeout=90)
    matrix, counts, accepted = compare(expected, baseline, tokens, raw.read_text(encoding="utf-8"),
                                       args.strict)
    evidence.update(counts=counts, accepted=accepted)
    (out / "matrix.tsv").write_text(matrix, encoding="utf-8", newline="\n")
    (out / "summary.json").write_text(
        json.dumps(evidence, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )
    print(matrix, end="")
    print(f"TASK-014 NovaCLR strict={args.strict} accepted={accepted} {dict(counts)}")
    return 0 if accepted else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("output", type=Path, help="new directory for the report")
    parser.add_argument("--reference", type=Path, help="trusted existing oracle directory")
    parser.add_argument("--new-run", action="store_true", help="use a new child of output")
    parser.add_argument("--strict", action="store_true", help="require all entries to execute")
    try:
        return run(parser.parse_args())
    except (OSError, KeyError, TypeError, ValueError, subprocess.SubprocessError) as error:
        print(f"TASK-014 verification failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
