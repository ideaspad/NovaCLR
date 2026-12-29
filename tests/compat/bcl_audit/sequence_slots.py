"""Check application IL forwarding IEnumerable<int> through closed methods.

The consumer calls Sum. Its existing native route is measured separately by
sum_cases.py. These tests claim only the verified local invocation chain.
Run sequence_slots.py --hosts HOSTS --out NEW with SDK 10.0.403, .NET 10.0.14
and the priority_plain and bcl_audit_host executables. Exits 0 on agreement.
"""
import argparse
from pathlib import Path
import subprocess

from external_cases import build
from migration import require, run


SOURCE = r"""
using System;
using System.Collections.Generic;
using System.Linq;

public static class SequenceSlots
{
    private static class Holder<T>
    {
        public static IEnumerable<T> Pass<U>(IEnumerable<T> source) => source;
    }

    private static IEnumerable<T> Relay<T>(IEnumerable<T> source) => source;
    private static int Fold(IEnumerable<int> source) => source.Sum();
    private static int Check<T>(IEnumerable<T> source) => source is null ? 13 : 19;

    public static int Plain(int x) => Fold(new int[] { x });
    public static int Closed(int x) => Fold(Relay<int>(new int[] { x }));
    public static int Owner(int x) => Fold(Holder<int>.Pass<uint>(new int[] { x }));
    public static int Null(int x) => Check<int>(x == 0 ? null : new int[] { x });
    public static int Aliased(int x)
    {
        int[] data = new int[2];
        IEnumerable<int> items = Relay<int>(data);
        data[0] = x;
        data[1] = 1;
        try { return Fold(items); }
        catch (OverflowException e) { return e.HResult; }
    }
    public static int List(int x)
    {
        var items = new List<int> { x };
        IEnumerable<int> alias = Relay<int>(items);
        items.Add(1);
        try { return Fold(alias); }
        catch (OverflowException e) { return e.HResult; }
    }
    public static int EmptyArray(int x) => Fold(new int[0]);
    public static int EmptyList(int x) => Fold(new List<int>());
    private static IEnumerable<T> Pick<T>(IEnumerable<T> first, IEnumerable<T> second, int index)
    {
        IEnumerable<T> result = first;
        while (index > 0)
        {
            result = second;
            index--;
        }
        return result;
    }
    public static int SelectSource(int x) =>
        Fold(Pick<int>(new int[] { x }, new List<int> { 9 }, x > 0 ? 1 : 0));

    public static int WrongMethod(int x) => Check<uint>(null);
    public static int WrongOwner(int x) => Holder<uint>.Pass<int>(null) is null ? 1 : 0;

    private static void Row(string name, Converter<int, int> method)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("SequenceSlots\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method)));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception("runtime");
        Row(nameof(Plain), Plain);
        Row(nameof(Closed), Closed);
        Row(nameof(Owner), Owner);
        Row(nameof(Null), Null);
        Row(nameof(Aliased), Aliased);
        Row(nameof(List), List);
        Row(nameof(EmptyArray), EmptyArray);
        Row(nameof(EmptyList), EmptyList);
        Row(nameof(SelectSource), SelectSource);
        Row(nameof(WrongMethod), WrongMethod);
        Row(nameof(WrongOwner), WrongOwner);
    }
}
"""


def verify(hosts, out):
    out.mkdir(parents=True)
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf8")
    dll = build(out / "caller", "SequenceProbe", SOURCE, "<LangVersion>14</LangVersion><OutputType>Exe</OutputType></PropertyGroup>")
    reference = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", dll], timeout=60)
    rows = reference.decode("ascii").splitlines()
    methods = ("Plain", "Closed", "Owner", "Null", "Aliased", "List",
               "EmptyArray", "EmptyList", "SelectSource", "WrongMethod", "WrongOwner")
    require([r.split("\t")[:2] for r in rows] == [["SequenceSlots", n] for n in methods], "oracle")
    require(all(len(row.split("\t")) == 7 for row in rows), "oracle width")
    (out / "reference.tsv").write_bytes(reference)
    for label, selected, status in (("accepted", rows[:-2], 0), ("rejected", rows[-2:], 1)):
        cases = out / (label + ".tsv")
        cases.write_text("\n".join(selected) + "\n", encoding="ascii")
        plain = run(hosts / "priority_plain.exe", dll, cases, status=status)
        audit = run(hosts / "bcl_audit_host.exe", dll, cases, out / (label + ".dispatch.tsv"),
                    out / (label + ".managed.tsv"), status=status)
        require(plain == audit, plain + audit)
        for row in selected:
            name = "SequenceSlots::" + row.split("\t")[1]
            if not status:
                require("PASS " + name + " 5" in plain, plain)
            else:
                failures = [line for line in plain.splitlines() if line.startswith(name + " input=")]
                require(len(failures) == 5 and all(line.endswith(" status=5") for line in failures), plain)
        if status:
            require(plain.count("unsupported typed slot") == 5 * len(selected), plain)
        print(plain, end="")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.out.resolve())
