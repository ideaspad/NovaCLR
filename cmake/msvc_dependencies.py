"""Compile one C/C++ input and publish the MSVC include graph to Ninja.

Called by NOVACLR_MSVC_SOURCE_DEPENDENCIES with DEPFILE OBJECT SOURCE CL ARG...
A missing, malformed or mismatched report fails the edge and removes its object.
"""
import json
import os
from pathlib import Path
import subprocess
import sys


def escape(path):
    # Ninja accepts forward slashes for Windows paths in Make-style depfiles.
    if not path or any(c in path for c in "\0\r\n\t"):
        raise ValueError(f"invalid dependency path {path!r}")
    return (path.replace("\\", "/").replace("$", "$$")
            .replace("#", "\\#").replace(" ", "\\ "))


def dependencies(report, output, source):
    data = json.loads(report.read_bytes())["Data"]
    if not os.path.samefile(data["Source"], source):
        raise ValueError("dependency report belongs to another source")
    if data.get("ImportedModules") or data.get("ImportedHeaderUnits"):
        raise ValueError("module dependencies require a different build rule")
    includes = data["Includes"]
    if not isinstance(includes, list) or not all(
        isinstance(p, str) and os.path.isabs(p) for p in includes
    ):
        raise ValueError("invalid MSVC include list")
    inputs = " ".join(escape(p) for p in [source, *includes])
    return f"{escape(str(output))}: {inputs}\n"


def compile_one(depfile, output, source, *command):
    depfile, output = Path(depfile), Path(output)
    report = Path(str(depfile) + ".json")
    complete = False
    try:
        # Failed or interrupted commands can leave files from another build.
        report.unlink(missing_ok=True)
        depfile.unlink(missing_ok=True)
        result = subprocess.run(command, check=False)
        if result.returncode:
            return result.returncode
        depfile.write_text(dependencies(report, output, source), encoding="utf-8", newline="\n")
        complete = True
        return 0
    finally:
        if not complete:
            output.unlink(missing_ok=True)
            depfile.unlink(missing_ok=True)
        report.unlink(missing_ok=True)


if __name__ == "__main__":
    try:
        sys.exit(compile_one(*sys.argv[1:]))
    except (KeyError, TypeError, ValueError, OSError) as error:
        sys.exit(f"MSVC dependency generation failed: {error}")
