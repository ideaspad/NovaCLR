"""Compare MakeGenericMethod constraint failures and physical CoreLib calls to .NET 10.0.14."""

import argparse
from collections import Counter
from hashlib import sha256
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
FX = Path("C:/Program Files/dotnet/shared/Microsoft.NETCore.App/10.0.14")
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
# Per row, require all independently predicted C# comparisons on the oracle,
# including both inner and outer messages. The result alone is insufficient.
MASKS = {
    "ConstructorFailure": 7, "DependentFailure": 127, "FirstFailure": 7, "InstanceFailure": 7,
    "LocalAndArraySignature": 7, "ReferenceSignature": 7, "RepeatedFailures": 15,
    "SignatureFailure": 7, "StructFailure": 7, "UnicodeSignature": 7,
}


def prepare(work, priority):
    source = work / "trial"
    (source / "oracle").mkdir(parents=True)
    for name in ("Priority.csproj", "verify.py", "oracle/Program.cs", "oracle/Oracle.csproj"):
        shutil.copyfile(priority / name, source / name)
    fixture = (HERE / "generic_method_constraint_failure.cs.in").read_text(encoding="utf-8")
    # Exercise an actual local TypeDef with the same RID as CoreLib System.Void.
    # Keep these private padding classes out of the regular priority fixture.
    marker = "internal class ConstraintParent"
    if fixture.count(marker) != 1:
        raise ValueError("missing local signature type")
    padding = "".join(f"internal sealed class Padding{i} {{ }}\n" for i in range(538))
    fixture = fixture.replace(marker, padding + marker)
    fixture += """
public static class SignatureOwnerCases
{
    public static int Token(int input) => typeof(ConstraintParent).MetadataToken ^ input;
}
"""
    (source / "GenericMethodConstraintCases.cs").write_text(fixture, encoding="utf-8")
    sys.path.insert(0, str(source))
    import verify

    output = work / "fx"
    output.mkdir()
    count = verify.prepare(output)
    rows = (output / "cases.tsv").read_text(encoding="utf-8").splitlines()
    if count != len(MASKS) + 1 or len(rows) != count:
        raise ValueError("incomplete oracle")
    names = []
    for row in rows:
        owner, method, *values = row.split("\t")
        mask = MASKS[method] if owner == "GenericMethodConstraintCases" else None
        if (owner, method) == ("SignatureOwnerCases", "Token"):
            mask = 0x0200021C
        if mask is None or [int(value) for value in values] != [mask ^ arg for arg in INPUTS]:
            raise ValueError(row)
        names.append(f"{owner}::{method}")
    if len(set(names)) != count:
        raise ValueError("duplicate oracle row")
    return names


# The managed wrapper and VM import share a name and have different tokens.
EDGES = {
    "06000841": ("0600874E", "IL_00CA", "06000841", "System.RuntimeType::ValidateGenericArguments"),
    "0600872A": ("06004BFD", "IL_02AD", "060006EF", "System.Reflection.RuntimeMethodInfo::ToString"),
    "06000794": ("0600872A", "IL_0045", "06000794", "System.RuntimeMethodHandle::ConstructInstantiation"),
    "06000793": ("06000794", "IL_0016", "06000793", "System.RuntimeMethodHandle::ConstructInstantiation"),
    "06008538": ("0600872A", "IL_0066", "06008538", "System.Reflection.MethodBase::AppendParameters"),
    "06001A5D": ("06008538", "IL_002B", "06001A5D", "System.MemoryExtensions::TrimEnd"),
}


def audit(work, names):
    fixture = sha256((work / "fx/Priority.dll").read_bytes()).hexdigest()
    events = Counter()
    stack = []
    total = 0
    with (work / "managed.tsv").open(encoding="utf-8") as stream:
        for line in stream:
            total += 1
            fields = line.rstrip().split("\t")
            case, caller, origin, offset, operand, image, token, name, action = fields
            if case not in names or image != CORE or caller not in (CORE, fixture):
                raise ValueError(line)
            if action == "enter":
                stack.append(fields[:-1])
            elif action in ("return", "unwind"):
                if not stack or stack.pop() != fields[:-1]:
                    raise ValueError("unpaired edge " + line)
            elif action == "throw":
                if not stack or stack[-1][6] != token or (origin, offset, token) != ("06000841", "IL_0099", "06000841"):
                    raise ValueError("wrong throw site " + line)
            elif action != "service":
                raise ValueError(line)
            if token in EDGES and action != "throw":
                if caller != CORE or (origin, offset, operand, name) != EDGES[token]:
                    raise ValueError("incorrect physical edge " + line)
                if (action == "service") != (token == "06000793"):
                    raise ValueError("incorrect managed boundary " + line)
            events[case.split("::")[1], token, action] += 1
    if stack:
        raise ValueError("unterminated managed calls")
    for case in MASKS:
        count = len(INPUTS) * (2 if case == "RepeatedFailures" else 1)
        success = len(INPUTS) * (2 if case in ("DependentFailure", "RepeatedFailures") else
                                 0 if case == "SignatureFailure" else 1)

        def check(token, action, expected):
            if events[case, token, action] != expected:
                raise ValueError((case, token, action, expected, events[case, token, action]))

        for token in ("0600872A", "06000794", "06008538", "06008539", "06004BFD", "06000C88"):
            check(token, "enter", count)
            check(token, "return", count)
            check(token, "service", 0)
        check("06000793", "service", count)
        for action in ("enter", "throw", "unwind"):
            check("06000841", action, count)
        for action in ("enter", "return"):
            check("06001A5D", action, 2 * len(INPUTS) if case == "ReferenceSignature" else 0)
            check("06000913", action, success)
        check("0600874E", "enter", count + success)
        check("0600874E", "unwind", count)
        check("0600874E", "return", success)
    print(f"Validated {total} events including the managed formatter, exception sites and closed method cache.")


def run(work, args):
    core = FX / "System.Private.CoreLib.dll"
    if sha256(core.read_bytes()).hexdigest() != CORE:
        raise ValueError("unexpected CoreLib")
    names = prepare(work, args.priority_root.resolve(strict=True))
    expected = [f"PASS {name} {len(INPUTS)}" for name in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(names) * len(INPUTS)} exceptions=0")
    for label, host in (("plain", args.plain), ("audit", args.audit)):
        images = [FX / "System.Runtime.dll", core]
        if label == "audit":
            images.reverse()
        extra = ["raw.tsv", "managed.tsv"] if label == "audit" else []
        load = [item for image in images for item in ("--load", image)]
        command = [host.resolve(strict=True), *load, "fx/Priority.dll", "fx/cases.tsv", *extra]
        result = subprocess.run(command, cwd=work, capture_output=True, timeout=420)
        (work / f"{label}.out").write_bytes(result.stdout)
        (work / f"{label}.err").write_bytes(result.stderr)
        if result.returncode or result.stderr or result.stdout.decode().splitlines() != expected:
            raise ValueError((label, result.returncode, result.stdout, result.stderr))
        print(label, expected[-1], flush=True)
    audit(work, names)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--priority-root", type=Path, default=HERE.parent)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="new folder for reference and trace evidence")
    options = parser.parse_args()
    if options.output:
        options.output.mkdir(parents=True)
        run(options.output.resolve(), options)
    else:
        with tempfile.TemporaryDirectory(prefix="method-constraints-") as folder:
            run(Path(folder), options)
