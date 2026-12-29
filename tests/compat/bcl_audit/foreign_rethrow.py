"""Cross-image rethrow and finally order, including same-type replacement.

python -B tests/compat/bcl_audit/foreign_rethrow.py --hosts HOSTS --runtime FX --out NEW
Use Windows x64, .NET 10.0.14 and both priority hosts. Keep the fresh output.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework, reference


LEAF = """using System;

public static class Source
{
    public static int Run(int x, ref int path)
    {
        try
        {
            path = path * 10 + 1;
            if (x == 0 || x == -1) throw null;
            return checked(-x);
        }
        finally { path = path * 10 + 2; }
    }
}"""

BRIDGE = """using System;

public static class Relay
{
    public static int Run(int x, ref int path)
    {
        try { return Source.Run(x, ref path); }
        catch (Exception)
        {
            path = path * 10 + 3;
            throw;
        }
        finally
        {
            path = path * 10 + 5;
            if (x == -1) throw null;
        }
    }
}"""

APP = r"""using System;

public static class Entry
{
    public static int Run(int x)
    {
        int path = 0;
        Exception first = null;
        try
        {
            try { Relay.Run(x, ref path); }
            catch (Exception e) when (first == null && (first = e) != null &&
                                      (path = path * 10 + 4) == -1)
            {
                return -1;
            }
            catch (Exception e)
            {
                if (x == int.MinValue ? e is not OverflowException : e is not NullReferenceException)
                    return -2;
                path = path * 10 + (first == e ? 6 : 7);
                try { if (x == 0) throw null; }
                catch (NullReferenceException nested)
                {
                    if (nested == first) return -3;
                    path = path * 10 + 2;
                }
                throw;
            }
            finally { path = path * 10 + 8; }
        }
        catch (Exception e)
        {
            path = path * 10 + (first == e ? 9 : 0);
        }
        return path;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\tRun\t" + string.Join("\t", Array.ConvertAll(inputs, Run)));
    }
}"""


# Entry and each library have a MethodDef 06000001. The image digest and
# the call operand distinguish the frames. Check the raw stream so suspend
# and resume are visible as well as the final return/unwind.
def check_events(out, app, bridge, leaf):
    def rows(label):
        text = (out / (label + ".tsv")).read_text(encoding="utf-8")
        return [tuple(line.split("\t")) for line in text.splitlines()]

    entry, relay, source = "Entry::Run", "Relay::Run", "Source::Run"
    method = "06000001"
    call = (entry, app, method, "IL_0007", "0A00000D", bridge, method, relay)
    child = (entry, bridge, method, "IL_0002", "0A00000C", leaf, method, source)
    dispatch = []
    events = []
    for x in (0, 1, -1, -2147483648, 2147483647):
        outcome = "return" if x > 0 else "unwind"
        dispatch.extend([(entry, call[3], "28", call[4], entry, method),
                         (relay, call[3], "20000" if x > 0 else "20001", method, entry, method)])
        events.extend([call + ("enter",), child + ("enter",)])
        if x <= 0:
            il = "IL_0014" if x == -2147483648 else "IL_0011"
            events.append((entry, leaf, method, il, "00000000", leaf, method, source, "throw"))
        events.append(child + (outcome,))
        if x <= 0:
            # The original rethrow starts one search. A second starts only
            # when the relay finally replaces it with another null throw.
            sites = [("IL_0014", "rethrow")]
            if x == -1:
                sites.append(("IL_0024", "throw"))
            for il, kind in sites:
                site = (entry, bridge, method, il, "00000000", bridge, method, relay)
                events.extend(site + (event,) for event in (kind, "suspend", "resume"))
        events.append(call + (outcome,))
    require(rows("managed") == events, "wrong linked throw, search, rethrow or unwind")
    require(rows("dispatch") == dispatch, "wrong relay dispatch")


def run(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    props = "<LangVersion>14.0</LangVersion></PropertyGroup>"
    leaf = build(out / "leaf", "SourceLib", LEAF, props)
    bridge = build(out / "bridge", "RelayLib", BRIDGE, props + reference("SourceLib", "leaf"))
    app = build(out / "app", "Rethrow", APP,
                "<OutputType>Exe</OutputType>" + props + reference("RelayLib", "bridge"))
    for lib in (leaf, bridge):
        require(app.with_name(lib.name).read_bytes() == lib.read_bytes(), lib.name)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app], timeout=60)
    cases = out / "cases.tsv"
    cases.write_bytes(oracle)
    # The caller filter stores the first exception before Relay's cleanup.
    # 6/9 mean same reference, 7/0 mean a new exception of the same type.
    # Only input 0 enters a second, unrelated catch before the final rethrow.
    require(oracle.split() == b"Entry Run 123456289 1258 12345780 12345689 1258".split(), oracle)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    digests = {f: hashlib.sha256(f.read_bytes()).hexdigest()
               for f in (app, bridge, leaf, *fx, cases, plain, audit)}
    (out / "inputs.sha256").write_text("".join(
        f"{h}  {f.name}\n" for f, h in digests.items()), encoding="utf-8")
    results = []
    for host in (plain, audit):
        traces = [out / "dispatch.tsv", out / "managed.tsv"] if host == audit else []
        proc = subprocess.run([host, *args([leaf, bridge, *fx]), app, cases, *traces],
                              capture_output=True, timeout=90)
        raw = proc.stdout + proc.stderr
        (out / f"{host.stem}.log").write_bytes(raw)
        results.append((proc.returncode, raw.decode().splitlines()))
    require(results[0] == results[1], "hosts differ")
    require(results[0] == (0, ["PASS Entry::Run 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]),
            results[0])
    check_events(out, digests[app], digests[bridge], digests[leaf])
    require(all(hashlib.sha256(f.read_bytes()).hexdigest() == h for f, h in digests.items()),
            "inputs changed during replay")
    print("PASS both hosts: 5 cross-image paths against .NET 10.0.14")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    options = parser.parse_args()
    run(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())

