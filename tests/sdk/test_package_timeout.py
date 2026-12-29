"""Check TASK-010 package deadlines without invoking CMake or a compiler."""

import contextlib
import io
import importlib.util
from pathlib import Path
import subprocess
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import verify_package as package


class PackageTimeoutTests(unittest.TestCase):
    def invoke(self, action, elapsed, reject=None):
        def simulate(command, *, timeout, **kwargs):
            if elapsed > timeout:
                raise subprocess.TimeoutExpired(command, timeout)
            output = reject or f"{package.EXPECTED}\n{package.BATCH_EXPECTED}"
            return subprocess.CompletedProcess(command, int(bool(reject)), output.encode())

        with patch.object(package.subprocess, "run", side_effect=simulate) as run:
            with contextlib.redirect_stdout(io.StringIO()):
                package.invoke(Path("."), package.TOOL, action, Path("local.2"), reject=reject)
            run.assert_called_once()

    def test_build_allows_setup_and_replay_around_cold_compile(self):
        self.invoke("build", 900 + 60)
        self.invoke("build", 1800)
        with self.assertRaises(subprocess.TimeoutExpired):
            self.invoke("build", 1801)

    def test_stock_cold_build_timeout_stops_before_consumption(self):
        driver = Path(__file__).resolve().parents[1] / "compat/sdk/run.py"
        spec = importlib.util.spec_from_file_location("stock_sdk", driver)
        stock = importlib.util.module_from_spec(spec)
        with patch.object(sys, "path", sys.path.copy()):
            spec.loader.exec_module(stock)
        args = SimpleNamespace(install=None, package=None, sha256=None)
        with (patch.object(stock.sdk, "toolchain"), patch.object(stock, "reference"),
              patch.object(stock, "consume") as consume, patch.object(stock.sdk, "verify") as verify,
              patch.object(stock.subprocess, "run", side_effect=subprocess.TimeoutExpired("build", 1800)) as run):
            with self.assertRaises(subprocess.TimeoutExpired):
                stock.verify(args, Path("."))
            run.assert_called_once()
            self.assertEqual(run.call_args.args[0][3], "build")
            self.assertEqual(run.call_args.kwargs["timeout"], 1800)
            verify.assert_not_called()
            consume.assert_not_called()

    def test_verify_and_early_rejection_keep_original_deadline(self):
        for action, reject in (("verify", None), ("build", "already exists")):
            with self.subTest(action=action):
                self.invoke(action, 900, reject)
                with self.assertRaises(subprocess.TimeoutExpired):
                    self.invoke(action, 901, reject)


if __name__ == "__main__":
    unittest.main()
