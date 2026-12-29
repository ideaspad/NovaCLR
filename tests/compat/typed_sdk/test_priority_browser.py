"""Offline browser command and archive checks. No browser is started."""

from contextlib import redirect_stdout
from copy import deepcopy
import hashlib
import io
import json
from pathlib import Path
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import priority_browser as web
import priority_framework
import replay_browser as archive
from priority_wasm import CLOCK


HISTORICAL = ("Microsoft.VisualBasic.Core.dll", "System.Runtime.dll", "System.Private.CoreLib.dll")
JSON_SET = (*HISTORICAL, "System.Memory.dll", "System.Text.Encodings.Web.dll", "System.Text.Json.dll")
COLLECTION_SET = (*JSON_SET, "System.Collections.dll")
LINKED_SET = (*JSON_SET, "System.Threading.Thread.dll", "System.Linq.Expressions.dll",
         "System.Diagnostics.Tracing.dll", "System.Runtime.InteropServices.dll", "System.Reflection.Metadata.dll")
THREAD_SET = (*LINKED_SET,
         "System.Collections.dll",
         "System.Linq.dll",
         "System.Threading.dll",
         )
NAMES = (*THREAD_SET, "System.Numerics.Vectors.dll", "System.Runtime.Intrinsics.dll")
X86 = tuple("win-x86/" + name for name in NAMES)
MODULE = b"mock web module"
PAGE_STUB = r"""
const calls = [];
Object.defineProperty(globalThis, "navigator", {value: {userAgent: "Chrome/123"}});
globalThis.fetch = async (url, options) => {
    if (url === "bundle.wasm") return {
        ok: true,
        arrayBuffer: async () => new TextEncoder().encode("mock web module").buffer
    };
    if (url !== "report") throw Error("unexpected request");
    console.log(JSON.stringify({calls, report: JSON.parse(options.body)}));
};
globalThis.loadNova = async module => ({
    callMain(argv) {
        calls.push([...argv]);
        argv.unshift("client");
        for (const line of diagnostics) module.printErr(line);
        module.print("TOTAL 5");
        module.onExit(1);
        return 1;
    }
});
"""


def diagnostic_lines():
    lines = []
    for x in web.INPUTS:
        lines.append(f"{CLOCK} input={x} expected=0 actual=-2147483648 status=5")
        lines.append("  invoke: 0x06000001 IL_0007: process CPU time unavailable")
    return lines


def page_run(framework):
    script = web.browser_page(framework).decode().split("<script>")[1].partition("</script>")[0]
    js = "const diagnostics = " + json.dumps(diagnostic_lines()) + ";\n" + PAGE_STUB + script
    proc = subprocess.run(["node", "-"], input=js.encode(), capture_output=True, check=True, timeout=30)
    return json.loads(proc.stdout)


def write_json(path, body):
    path.write_text(json.dumps(body), encoding="utf-8")
    return web.digest(path)


class BrowserFrameworkTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.pair = self.root / "priority-linked"
        self.out = self.root / "web"
        self.pair.mkdir()
        for name in (*web.FILES, "lf.tsv"):
            (self.pair / name).write_bytes(name.encode())
        self.record = {"paired_summary_sha256": "a" * 64, "methods": 1, "rows": len(web.INPUTS),
                       "sha256": {p.name: web.digest(p) for p in self.pair.iterdir()}}
        self.args = SimpleNamespace(work=self.root, pair=self.pair, out=self.out, wasm=self.root,
                                    packs=self.root)
        self.runs = web.Reports((case, diagnostic_lines(), "TOTAL 5", hashlib.sha256(b"TOTAL 5\n").hexdigest())
                                for case in web.FILES[1:])

    def render(self, framework, expected_images=X86):
        data = page_run(framework)
        flags = [value for name in expected_images for value in ("--load", "/" + name)] if framework else []
        expected = [[*flags, "/Priority.dll", "/" + case] for case in web.FILES[1:]]
        self.assertEqual(data["calls"], expected)
        web.validate(data["report"], MODULE, self.runs, "chrome.exe", framework)
        return data["report"]

    def build(self):
        tools = SimpleNamespace(env={}, cc=["cc"], cxx=["cxx"])
        with patch.object(web, "Toolchain", return_value=tools), patch.object(web, "run") as run:
            framework = web.build(self.args, self.record)
        link = run.call_args.args
        embedded = [link[i + 1] for i, arg in enumerate(link) if arg == "--embed-file"]
        self.assertEqual(embedded, [f"{name}@/{name}" for name in (*web.FILES, *framework)])
        return framework

    def synthetic_framework(self, names=NAMES):
        # Exercise each complete framework set with tiny temporary byte strings.
        # Only this test's private in-memory digest constants are replaced.
        pins = {}
        for arch in ("win-x64", "win-x86"):
            folder = self.pair / arch
            folder.mkdir()
            for name in names:
                (folder / name).write_text(f"{arch}/{name}", encoding="ascii")
            pins[arch] = {name: web.digest(folder / name) for name in names}
        label = {HISTORICAL: "PINNED", JSON_SET: "JSON_PRIORITY",
                 COLLECTION_SET: "COLLECTION_PRIORITY", LINKED_SET: "LINKED_PRIORITY",
                 THREAD_SET: "THREAD_PRIORITY", NAMES: "PRIORITY"}[names]
        scoped = patch("priority_framework." + label, pins)
        scoped.start()
        self.addCleanup(scoped.stop)
        self.record["framework_sha256"] = deepcopy(pins)

    def summarize(self, report, framework):
        previous = write_json(self.pair / "summary.json", self.record)
        (self.out / "bundle.wasm").write_bytes(MODULE)
        (self.out / "bundle.js").write_bytes(b"JS placeholder")
        reports = {}
        for name in ("chrome.exe", "msedge.exe"):
            result = deepcopy(report)
            if name == "msedge.exe":
                result["userAgent"] += " Edg/123"
            reports[name] = {"sha256": write_json(self.out / (name + ".json"), result),
                             "user_agent": result["userAgent"], "platform_differences": [0, 0, 0],
                             "unsupported_clock_rows_per_run": len(web.INPUTS), "matched_x86_lf": 0}
        return {"priority_sha256": previous, "paired_sha256": self.record["paired_summary_sha256"],
                "files": {f: web.digest(self.out / f) for f in (*web.FILES, *framework, "bundle.js", "bundle.wasm")},
                "complete_match": False, "release_approval": None, "reports": reports, "methods": 1,
                "rows": len(web.INPUTS)}

    def replay(self, summary):
        pin = write_json(self.out / "summary.json", summary)
        with patch.object(archive, "expected", return_value=(["TOTAL 5"], [], [])), \
                patch.object(archive, "expected_runs", return_value=self.runs), redirect_stdout(io.StringIO()):
            archive.replay(self.out, pin, self.pair, summary["priority_sha256"])

    def test_capture_and_archive_load_order(self):
        for pins, expected in ((priority_framework.PINNED, HISTORICAL),
                               (priority_framework.JSON_PRIORITY, JSON_SET),
                               (priority_framework.COLLECTION_PRIORITY, COLLECTION_SET),
                               (priority_framework.LINKED_PRIORITY, LINKED_SET),
                               (priority_framework.THREAD_PRIORITY, THREAD_SET),
                               (priority_framework.PRIORITY, NAMES)):
            for arch in ("win-x64", "win-x86"):
                self.assertEqual(tuple(pins[arch]), expected)

    def test_legacy_page_and_replay(self):
        framework = self.build()
        self.assertEqual(framework, {})
        report = self.render(framework)
        self.assertTrue(all("argv" not in row for row in report["runs"]))
        self.replay(self.summarize(report, framework))
        report["runs"][1]["argv"] = ["--load", "/" + X86[0]]
        with self.assertRaisesRegex(ValueError, "unexpected framework"):
            web.validate(report, MODULE, self.runs, "chrome.exe")

    def test_linked_page_embed_replay_and_mutations(self):
        self.synthetic_framework()
        framework = self.build()
        self.assertEqual(tuple(framework), X86)
        self.assertFalse((self.out / "win-x64").exists())
        report = self.render(framework)
        summary = self.summarize(report, framework)
        self.replay(summary)
        changes = list(archive.framework_mutations(report))
        self.assertEqual(len(changes), 12)
        for row in changes:
            with self.assertRaisesRegex(ValueError, "framework arguments"):
                web.validate(row, MODULE, self.runs, "chrome.exe", framework)
        for name in X86:
            missing = deepcopy(summary)
            del missing["files"][name]
            with self.assertRaisesRegex(ValueError, "browser files"):
                self.replay(missing)
        stray = deepcopy(summary)
        stray["files"]["win-x64/" + NAMES[0]] = "0" * 64
        with self.assertRaisesRegex(ValueError, "browser files"):
            self.replay(stray)
        changed = self.out / X86[1]
        changed.write_bytes(b"wrong version")
        with self.assertRaisesRegex(ValueError, "browser win-x86"):
            self.replay(summary)
        summary["files"][X86[1]] = web.digest(changed)
        with self.assertRaisesRegex(ValueError, "paired win-x86"):
            self.replay(summary)

    def test_historical_framework_page_and_replay(self):
        self.synthetic_framework(HISTORICAL)
        historical = tuple("win-x86/" + name for name in HISTORICAL)
        framework = self.build()
        self.assertEqual(tuple(framework), historical)
        self.replay(self.summarize(self.render(framework, historical), framework))

    def test_json_framework_page_and_replay(self):
        self.synthetic_framework(JSON_SET)
        expected = tuple("win-x86/" + name for name in JSON_SET)
        framework = self.build()
        self.assertEqual(tuple(framework), expected)
        self.replay(self.summarize(self.render(framework, expected), framework))

    def test_collection_framework_page_and_replay(self):
        self.synthetic_framework(COLLECTION_SET)
        expected = tuple("win-x86/" + name for name in COLLECTION_SET)
        framework = self.build()
        self.assertEqual(tuple(framework), expected)
        self.replay(self.summarize(self.render(framework, expected), framework))

    def test_linked_archive_page_and_replay(self):
        self.synthetic_framework(LINKED_SET)
        expected = tuple("win-x86/" + name for name in LINKED_SET)
        framework = self.build()
        self.assertEqual(tuple(framework), expected)
        self.replay(self.summarize(self.render(framework, expected), framework))

    def test_thread_archive_page_and_replay(self):
        self.synthetic_framework(THREAD_SET)
        expected = tuple("win-x86/" + name for name in THREAD_SET)
        framework = self.build()
        self.assertEqual(tuple(framework), expected)
        self.replay(self.summarize(self.render(framework, expected), framework))

    def test_incomplete_registration(self):
        self.synthetic_framework()
        for name in NAMES[len(HISTORICAL):]:
            changed = deepcopy(self.record)
            del changed["framework_sha256"]["win-x86"][name]
            with self.assertRaisesRegex(ValueError, "framework identity"):
                web.framework_files(self.pair, changed)

    def test_pair_cannot_downgrade_or_mix_architectures(self):
        self.synthetic_framework()
        with self.assertRaisesRegex(ValueError, "missing framework report"):
            web.framework_files(self.pair, {})
        self.record["framework_sha256"]["win-x86"] = self.record["framework_sha256"]["win-x64"]
        with self.assertRaisesRegex(ValueError, "framework identity"):
            self.build()
        self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
