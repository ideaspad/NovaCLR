"""Check typed borrow maps against the same three assemblies and inputs used by the ABI test."""

import subprocess


def verify_frame_probe(work, frames, images, oracle):
    _, *inputs = oracle[1].split()
    if len(images) != 3 or len(inputs) != 10 or not oracle[1].startswith("Inputs "):
        raise ValueError("expected three fixture assemblies and ten oracle inputs")
    # Raise divides by one only for zero. Observe accepts odd inputs.
    normal = sum(int(value) == 0 for value in inputs)
    accepted = sum(int(value) & 1 for value in inputs)
    fallback = len(inputs) - normal - accepted
    if not (normal and accepted and fallback):
        raise ValueError("expected normal return and both exception filter outcomes")
    result = subprocess.run([frames.resolve(strict=True), *images, *inputs], cwd=work, timeout=180,
                            encoding="utf-8", errors="replace", capture_output=True)
    (work / "frames.txt").write_text(result.stdout, encoding="utf-8")
    (work / "frames.log").write_text(result.stderr, encoding="utf-8")
    if result.returncode:
        raise RuntimeError(f"frame probe exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    # A returned reference is a separate rejection case for the v1 subset.
    expected = oracle[2:-1]
    actual = result.stdout.splitlines()
    if not oracle[-1].startswith("Returned ") or len(expected) != 16 or actual != expected:
        raise ValueError(f"frame probe expected {expected!r}, got {actual!r}")
    print(f"NovaCLR typed frame probe rows={len(expected) * len(inputs)} {result.stderr.strip()} "
          f"normal_inputs={normal} accepted_inputs={accepted} fallback_inputs={fallback}")
