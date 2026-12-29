"""Run from CTest or with --native CONSUMER --out DIRECTORY. See README.txt."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def prepare(work):
    env = {**os.environ, "DOTNET_PROCESSOR_COUNT": "1", "DOTNET_CLI_UI_LANGUAGE": "en"}
    env.pop("PLATFORM" if os.name == "nt" else "Platform", None)
    env.pop("LIB", None)

    def run(label, *args):
        # Write as we go so a compiler timeout leaves the same evidence as
        # a normal nonzero exit. The four builds have separate artifact trees.
        output = work / f"{label}.stdout"
        errors = work / f"{label}.stderr"
        with output.open("wb") as stdout, errors.open("wb") as stderr:
            try:
                result = subprocess.run(["dotnet", *args], cwd=work, env=env, timeout=120,
                                        stdout=stdout, stderr=stderr)
            except subprocess.TimeoutExpired as exc:
                raise RuntimeError(f"{label} timed out, see {output.name} and {errors.name}") from exc
        if result.returncode != 0:
            raise RuntimeError(f"{label} failed\n{output.read_bytes()!r}\n{errors.read_bytes()!r}")
        return output.read_text(encoding="utf-8")

    sdk = run("sdk", "--version").strip()
    require(sdk.startswith("10."), f".NET 10 SDK required, found {sdk}")
    print(f"SDK {sdk}", flush=True)
    for label, project, options in [
        ("main", HERE.parent / "linked/Root/Root.csproj", []),
        ("peer", HERE / "Peer/Leaf.csproj", []),
        ("lower", HERE / "Peer/Leaf.csproj", ["-p:AssemblyVersion=0.9.0.0"]),
        ("oracle", HERE / "Reference.csproj", []),
    ]:
        run(label, "build", project, "-c", "Release", "--artifacts-path", work / label,
            "-p:NuGetAudit=false", "-m:1", "--nologo", *options)

    main = work / "main/bin/Root/release"
    images = [main / "Root.dll", main / "Middle.dll", main / "Leaf.dll",
              work / "peer/bin/Leaf/release/Leaf.dll", work / "lower/bin/Leaf/release/Leaf.dll"]
    reference = work / "oracle/bin/Reference/release/Reference.dll"
    rows = run("reference", reference, *images).splitlines()
    observations = (work / "reference.stderr").read_text(encoding="utf-8").splitlines()
    print("\n".join(observations), flush=True)
    for case in ("missing", "lower"):
        require(sum(line.startswith(f"{case} FileNotFoundException ") for line in observations) == 1,
                f"missing .NET negative control for {case}")
    require(len(rows) == 6, rows)
    expected = {}
    for index in range(2):
        for row, kind in zip(rows[index * 3:][:3], ("root", "leaf", "origin"), strict=True):
            owner, name, values = row.split("\t", 2)
            require((owner, name) == (str(index), kind), row)
            if kind == "origin":
                require("[Leaf.dll!Linked.Leaf.Evaluate]" in values, row)
            else:
                require(len(list(map(int, values.split("\t")))) == 5, row)
            expected[index, name] = values
    for kind in ("root", "leaf", "origin"):
        require(expected[0, kind] != expected[1, kind], f"non-discriminating reference for {kind}")
    return images, expected


def execute(native, work, images):
    # The ABI has one live process slot. Hold both processes at a pipe barrier
    # after exact binding and before invocation, without timing assumptions.
    root, middle, a, b, lower = images
    with ExitStack() as stack:
        barriers = stack.enter_context((work / "barriers.txt").open("w", encoding="utf-8"))
        pool = stack.enter_context(ThreadPoolExecutor(max_workers=2))
        processes = []
        try:
            for index, (first, second) in enumerate(((a, b), (b, a))):
                errors = stack.enter_context((work / f"host{index}.stderr").open("wb"))
                child = subprocess.Popen([native, root, middle, first, second, lower], cwd=work,
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors)
                processes.append(stack.enter_context(child))
            for generation in range(2):
                waiting = [pool.submit(child.stdout.readline) for child in processes]
                for index, future in enumerate(waiting):
                    try:
                        line = future.result(timeout=30).strip()
                    except TimeoutError as exc:
                        raise RuntimeError(f"host{index} barrier {generation} timed out") from exc
                    print(f"host{index} {line!r}", file=barriers, flush=True)
                    require(line == f"ready {generation}".encode("ascii"),
                            f"host{index} barrier {generation}: {line!r}")
                print(f"both ABI contexts ready, generation={generation}", flush=True)
                for child in processes:
                    child.stdin.write(b"G")
                    child.stdin.flush()
            results = []
            for index, child in enumerate(processes):
                stdout, _ = child.communicate(timeout=30)
                (work / f"host{index}.stdout").write_bytes(stdout)
                results.append(stdout.decode("utf-8").splitlines())
            for index, child in enumerate(processes):
                require(child.returncode == 0, f"host{index} exited {child.returncode}")
            return results
        finally:
            for child in processes:
                if child.poll() is None:
                    child.kill()


def compare(results, expected):
    for host, lines in enumerate(results):
        require(len(lines) == 10, lines)
        for generation in range(2):
            index = host ^ generation
            actual = lines[generation * 5:][:5]
            wanted = [
                f"{generation}\troot\t{expected[index, 'root']}",
                f"{generation}\tleaf\t{expected[index, 'leaf']}",
                f"{generation}\tpeer\t{expected[1 - index, 'leaf']}",
            ]
            require(actual[:3] == wanted, f"host{host} actual={actual[:3]} expected={wanted}")
            for line, kind in zip(actual[3:], ("single", "batch"), strict=True):
                owner, mode, message = line.split("\t", 2)
                require((owner, mode) == (str(generation), kind), line)
                require(("row=2 " in message if kind == "batch" else "row=" not in message), line)
                caller, separator, origin = message.partition(" origin=")
                require(separator and "0x06000001 IL_0001" in caller and
                        "[Root.dll!Linked.Root.Evaluate]" in caller and "System.OverflowException" in caller,
                        line)
                require(origin == expected[index, "origin"],
                        f"host{host} actual={line} expected origin={expected[index, 'origin']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="isolation-", dir=args.out.resolve()))
    native = args.native.resolve(strict=True)
    print(f"run={work.name}", flush=True)
    images, expected = prepare(work)
    files = [native, *images, work / "oracle/bin/Reference/release/Reference.dll"]
    hashes = [f"{hashlib.sha256(file.read_bytes()).hexdigest()}  " +
              (native.name if file == native else file.relative_to(work).as_posix()) for file in files]
    (work / "inputs.sha256").write_text("\n".join(hashes) + "\n", encoding="utf-8")
    try:
        compare(execute(native, work, images), expected)
    except Exception:
        for path in work.glob("host*.stderr"):
            print(path.name, path.read_text(encoding="utf-8", errors="replace"), flush=True)
        raise
    print("PASS ABI v1 isolation: 2 processes x 2 generations, 60 scalar and 60 batch results, "
          "8 checked overflow diagnostics")


if __name__ == "__main__":
    main()
