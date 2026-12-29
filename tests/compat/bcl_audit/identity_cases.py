"""Keep resource identities across calls without merging user literals or formatted messages."""
import argparse
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework


def prepare(out):
    caller = build(out / "caller", "ResourceCaller", r"""
using System;
public static class Entry {
    static string saved;
    static string formatted;
    static int[] kept;

    public static int Save(int x) {
        kept = new int[1];
        kept[0] = 8;
        try { return Math.Abs(int.MinValue); }
        catch (OverflowException e) { saved = e.Message; return saved.Length; }
    }
    public static int Identity(int x) {
        GC.Collect();
        try { return Math.Abs(int.MinValue); }
        catch (OverflowException e) { return kept[0] + (object.ReferenceEquals(saved, e.Message) ? 1 : 0); }
    }
    public static int Lit(int x) {
        const string text = "Negating the minimum value of a twos complement number is invalid.";
        return (text == saved ? 1 : 0) + (object.ReferenceEquals(saved, text) ? 2 : 0);
    }
    public static int Local(int x) { Save(x); return Identity(x); }
    public static int FormatSave(int x) {
        try { return Math.Clamp(x, 7, 1); }
        catch (ArgumentException e) { formatted = e.Message; return formatted.Length; }
    }
    public static int FormatFresh(int x) {
        GC.Collect();
        try { return Math.Clamp(x, 7, 1); }
        catch (ArgumentException e) {
            return (e.Message == formatted ? 1 : 0) + (object.ReferenceEquals(e.Message, formatted) ? 2 : 0);
        }
    }
    public static int Escape(int x) {
        try { return Math.Abs(int.MinValue); }
        catch (OverflowException e) { saved = e.Message; throw; }
    }
    public static void Main() {
        System.Globalization.CultureInfo.CurrentCulture = System.Globalization.CultureInfo.InvariantCulture;
        System.Globalization.CultureInfo.CurrentUICulture = System.Globalization.CultureInfo.InvariantCulture;
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (Converter<int,int> method in new Converter<int,int>[] { Save, Identity, Lit, FormatSave,
                                                                        FormatFresh, Identity, Local }) {
            Console.WriteLine("Entry\t" + method.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(values, method)));
        }
        foreach (int x in values) {
            try { Escape(x); throw new Exception(); } catch (OverflowException) { }
        }
        Console.WriteLine("Entry\tEscape\t0\t0\t0\t0\t0");
        Console.WriteLine("Entry\tIdentity\t" + string.Join("\t", Array.ConvertAll(values, Identity)));
    }
}""", "<OutputType>Exe</OutputType></PropertyGroup>")
    rows = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=90)
    (out / "resource.tsv").write_bytes(rows)
    return caller


def check(host, fx, out, caller):
    result = subprocess.run([host, *args(fx), caller, out / "resource.tsv"],
                            capture_output=True, timeout=160)
    log = (result.stdout + result.stderr).decode("utf-8", "replace").replace("\r", "")
    (out / (host.stem + ".log")).write_text(log, encoding="utf-8")
    require(result.returncode == 1 and "sentinel overwritten" not in log and
            log.count("status=") == log.count("status=6") == log.count("Entry::Escape input=") == 5 and
            log.count("System.OverflowException") == 5 and
            log.count("PASS Entry::Identity 5") == 3 and log.count("PASS Entry::") == 8, log)
    print(f"PASS {host.stem} 45 invocations including 5 expected failures")
    return log


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    opts = parser.parse_args()
    work = opts.out.resolve()
    work.mkdir(parents=True)
    images = framework(opts.runtime.resolve())
    client = prepare(work)
    plain, audit = (check(opts.hosts.resolve() / name, images, work, client)
                    for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    require(plain == audit, "resource identity and recovery differ between hosts")
