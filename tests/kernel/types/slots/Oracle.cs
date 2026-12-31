using System;
using ClosedSlots;

if (Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException("Wrong framework");

static void Check(Func<int, int> method, int x, int expected)
{
    int answer = method(x);
    if (answer != expected || method(x) != answer)
        throw new InvalidOperationException(method.Method.Name);
    Console.WriteLine($"{method.Method.DeclaringType.FullName}::{method.Method.Name}\t{x}\t{answer}");
}

foreach (int x in new[] { -7, 0, 41, int.MaxValue })
{
    Check(Entry.Overloads, x, unchecked(x * 3 + 36));
    Check(Entry.Qualified, x, unchecked(x * 3 + 66));
    Check(Entry.Join, x, unchecked(x + (x < 0 ? 11 : 21)));
    Check(Entry.Defaults, x, unchecked(x + 33));
    Check(Entry.Boxed, x, unchecked(x + 31));
    Check(Entry.Overrides, x, unchecked(x + (x < 0 ? 41 : 42)));
    Check(Entry.Forwarded, x, unchecked(x + 63));
    Check(Entry.Inherited, x, unchecked(x + 63));
    Check(Entry.Effect, x, x < 0 ? 54 : unchecked(x + 13));
    Check(Owners.Swap, x, unchecked(x + 70));
    Check(Owners.Cycle, x, unchecked(x + 71));
    Check(Owners.Direct, x, unchecked(x + 72));
    Check(Owners.Path, x, unchecked(x + 73));
    Check(Owners.Default, x, unchecked(x + 74));
    Check(Owners.Bounded, x, 75 + (x & 3));
}

if (Entry.Read(3) != 3 || Entry.Growth(2) != 9 || Entry.Read(3) != 4)
    throw new InvalidOperationException("Expected a finite Microsoft invocation");

if (Owners.Read(3) != 3 || Owners.Growth(2) != 78 || Owners.Wrap(2) != -68 ||
    Owners.Duplicate(2) != -69 || Owners.Constant(2) != -70 || Owners.Variant(2) != -71 ||
    Owners.Read(3) != 8)
    throw new InvalidOperationException("Expected finite owner substitutions and writes");
