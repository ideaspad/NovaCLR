"""Verify R9 seal_profile refusal against the Wasm installation produced by verify_wasm.py."""

import argparse
import base64
from pathlib import Path
import subprocess
import sys


HERE = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=HERE.parents[2])
    parser.add_argument("--prefix", required=True, type=Path)
    parser.add_argument("--packs", required=True, type=Path)
    parser.add_argument("--pack-version", default="10.0.16")
    parser.add_argument("--cases", required=True, type=Path)
    parser.add_argument("--browser", action="append", default=[])
    parser.add_argument("--node", default="node")
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    source = args.source.resolve()
    sys.path.insert(0, str(source / "tests/kernel/targets"))
    from verify_wasm import CASES, configure, digest, executable

    out = args.out.resolve()
    if out.is_relative_to(source) or out.is_relative_to(HERE.parents[2]):
        parser.error("Use a new directory outside the checkout")
    cases = args.cases.read_bytes()
    if digest(cases) != CASES:
        parser.error("Expected original KernelCases.dll from the reference suite")
    out.mkdir(parents=True, exist_ok=False)
    prefix = args.prefix.resolve()
    node = executable(args.node)
    env, em, python = configure(args.packs.resolve(), args.pack_version, node, out)

    def run(label, *command):
        log = out / f"{label}.log"
        with log.open("wb") as output:
            status = subprocess.run(command, cwd=out, env=env, stdout=output,
                                    stderr=subprocess.STDOUT, timeout=180, check=False)
        text = log.read_text(encoding="utf-8", errors="replace")
        if status.returncode:
            raise RuntimeError(f"{label} failed, see {log}\n{text[-1200:]}")
        return text

    run("compile", python, "-B", em / "emcc.py", "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-Wpadded", "-O1", "-I", prefix / "include", "-c", HERE / "profile_unsupported.c",
        "-o", "consumer.o")
    run("link", python, "-B", em / "em++.py", "-O1", "-fwasm-exceptions", "--no-entry",
        "-sMODULARIZE=1", "-sEXPORT_NAME=makeProfile", "-sALLOW_MEMORY_GROWTH=1",
        "-sEXPORTED_FUNCTIONS=_check_profile_unsupported,_malloc,_free", "consumer.o",
        prefix / "lib/libnovaclr.a", "-o", "profile.js")
    wasm = (out / "profile.wasm").read_bytes()
    script = """
const bytes = s => Uint8Array.from(atob(s), c => c.charCodeAt(0));
async function check(factory) {
  const m = await factory({wasmBinary: bytes('WASM_PAYLOAD')});
  const image = bytes('CASES_PAYLOAD');
  const p = m._malloc(image.length);
  if (!p) throw new Error('allocation failure');
  try {
    m.HEAPU8.set(image, p);
    const line = m._check_profile_unsupported(p, image.length);
    if (line) throw new Error('profile_unsupported.c line ' + line);
  } finally {
    m._free(p);
  }
  return 'R9 PROFILE UNSUPPORTED OK';
}
""".replace("WASM_PAYLOAD", base64.b64encode(wasm).decode("ascii")).replace(
        "CASES_PAYLOAD", base64.b64encode(cases).decode("ascii"))
    (out / "run.cjs").write_text(script + "check(require('./profile.js')).then(console.log);",
                                 encoding="utf-8")
    if "R9 PROFILE UNSUPPORTED OK" not in run("node", node, "run.cjs"):
        raise RuntimeError("Node did not finish, see node.log")
    print(f"Node passed, wasm SHA256 {digest(wasm)}")
    html = out / "test.html"
    html.write_text('<!doctype html><body><script src="profile.js"></script><script>' + script +
                    "check(makeProfile).then(s => document.body.textContent = s, "
                    "e => document.body.textContent = String(e));</script>", encoding="utf-8")
    for i, name in enumerate(args.browser):
        text = run(f"browser-{i}", executable(name), "--headless", "--no-first-run",
                   "--disable-background-networking", f"--user-data-dir={out / f'profile-{i}'}",
                   "--virtual-time-budget=15000", "--dump-dom", html.as_uri())
        if "<body>R9 PROFILE UNSUPPORTED OK</body>" not in text:
            raise RuntimeError(f"{name} did not finish, see browser-{i}.log")
        print(f"Passed {name}")


if __name__ == "__main__":
    main()
