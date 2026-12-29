"""Check the reviewed Windows x64 SDK host dependencies with synthetic MSVC reports."""

from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/sdk"))
import full_sdk
import local_sdk


PREFIX = "Dump of file host.exe\nFile Type: EXECUTABLE IMAGE\n"
SUMMARY = "\n  Summary\n        7000 .data\n      533000 .text\n"
BASE = PREFIX + "  Image has the following dependencies:\n    KERNEL32.dll\n    MSVCP140.dll"
DEPS = BASE + "\n    ADVAPI32.dll" + SUMMARY
FIRST = "  FB EnumDynamicTimeZoneInformation"
SECOND = "  128 GetDynamicTimeZoneInformationEffectiveYears"
TABLE = PREFIX + """  Section contains the following imports:

    ADVAPI32.dll
             140534000 Import Address Table
             1407014C0 Import Name Table
                     0 time date stamp
                     0 Index of first forwarder reference
"""
IMPORTS = TABLE + FIRST + "\n" + SECOND + SUMMARY


def replay(deps, symbols=IMPORTS):
    def mock_dumpbin(cwd, tool, switch, option, exe, *, env):
        assert (tool, switch, exe) == ("dumpbin", "/nologo", "host.exe")
        assert env["VSLANG"] == "1033"
        return {"/dependents": deps, "/imports:advapi32.dll": symbols}[option]
    with patch.object(local_sdk, "run", mock_dumpbin):
        return local_sdk.host_imports(Path.cwd())


class HostDependencies(unittest.TestCase):
    def test_reviewed(self):
        self.assertIs(full_sdk.base.host_imports, local_sdk.host_imports)
        self.assertEqual(replay(BASE + SUMMARY, ""), ["kernel32.dll", "msvcp140.dll"])
        for report in (IMPORTS, TABLE + FIRST + SUMMARY, TABLE + SECOND + SUMMARY):
            self.assertEqual(replay(DEPS, report), ["advapi32.dll", "kernel32.dll", "msvcp140.dll"])

    def test_reject_dependencies(self):
        for report in ("", BASE, DEPS.replace("KERNEL32.dll", ""),
                       DEPS.replace("ADVAPI32.dll", "advapi32.dll.exe"),
                       DEPS.replace("ADVAPI32.dll", "path/advapi32.dll"),
                       DEPS.replace("ADVAPI32.dll", "arbitrary.dll"),
                       DEPS.replace("ADVAPI32.dll", "some other text"),
                       DEPS.replace("ADVAPI32.dll", "ADVAPI32.dll\nadvapi32.dll"),
                       DEPS.replace("ADVAPI32.dll", "Delay Load Dependencies:\nADVAPI32.dll"),
                       DEPS + "extra.dll\n", DEPS + "noise\n"):
            with self.subTest(report=report), self.assertRaises(ValueError):
                replay(report)

    def test_reject_symbols(self):
        for report in ("", TABLE + SUMMARY, IMPORTS.replace("ADVAPI32.dll", "other.dll"),
                       IMPORTS.replace("imports:", "delay load imports:"),
                       IMPORTS.replace("Import Name Table", "Bound Import Table"),
                       IMPORTS.replace(FIRST, SECOND), IMPORTS.replace(FIRST, "Ordinal 251"),
                       IMPORTS.replace(FIRST, "FB #251"), IMPORTS.replace(FIRST, "FB Unreviewed"),
                       IMPORTS.replace(FIRST, FIRST.lower()), IMPORTS.replace(FIRST, FIRST + "W"),
                       IMPORTS.replace(FIRST, FIRST + " extra"), IMPORTS.replace(FIRST, "bad-row"),
                       IMPORTS.replace(FIRST, FIRST + "\n  111 ExtraSymbol"),
                       IMPORTS.replace(SECOND, SECOND + "\nADVAPI32.dll"), IMPORTS + IMPORTS):
            with self.subTest(report=report), self.assertRaises(ValueError):
                replay(DEPS, report)


if __name__ == "__main__":
    unittest.main()
