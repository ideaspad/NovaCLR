"""TASK-010 CMake install scope and timeouts, Python 3.11+ without build tools.

Run python -B tests/sdk/test_build_timeouts.py from the checkout.
Exit 0 requires the base component, snapshot inputs and all three timeouts.
"""

from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/sdk"))
import local_sdk


class InstallScope(unittest.TestCase):
    def test_snapshot_includes_cmake_config_but_sdk_installs_only_base(self):
        with TemporaryDirectory() as tmp:
            work = Path(tmp)
            package = work / "package"
            package.mkdir()
            with patch.object(local_sdk, "run") as run, patch.object(local_sdk, "build_fixture"):
                local_sdk.install(package, "/O2", work)
            config = "cmake/NovaCLRConfig.cmake"
            self.assertEqual((work / "source" / config).read_bytes(),
                             (local_sdk.ROOT / config).read_bytes())
            installs = [call.args for call in run.call_args_list if "--install" in call.args]
            self.assertEqual(installs, [
                (work, "cmake", "--install", "build", "--prefix", package, "--component", "NovaCLRBase"),
            ])


class BuildTimeouts(unittest.TestCase):
    def test_cmake_timeout_stops_install(self):
        stages = [("-S", 240), ("--build", 900), ("--install", 240)]
        for count, (stage, seconds) in enumerate(stages, 1):
            with self.subTest(stage=stage), TemporaryDirectory() as tmp:
                calls = []

                def run(args, *, timeout, **kwargs):
                    self.assertEqual(args[0], "cmake")
                    calls.append((args[1], timeout))
                    if args[1] == stage:
                        raise subprocess.TimeoutExpired(args, timeout)
                    return subprocess.CompletedProcess(args, 0, stdout=b"")

                work = Path(tmp)
                with patch.object(subprocess, "run", run), self.assertRaises(subprocess.TimeoutExpired) as error:
                    local_sdk.install(work / "package", "/O2", work)
                self.assertEqual(calls, stages[:count])
                self.assertEqual(error.exception.cmd[1], stage)
                self.assertEqual(error.exception.timeout, seconds)


if __name__ == "__main__":
    unittest.main()
