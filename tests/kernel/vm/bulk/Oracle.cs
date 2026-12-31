using System;
using System.Runtime.CompilerServices;
using Transit;

if (Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException();

// The independent x64 reference run certifies the physical boundary used
// for the slot-by-slot checks. No address crosses into the target runtime.
static void CheckLayout()
{
    Cases.Nested element = default;
    ref byte origin = ref Unsafe.As<Cases.Nested, byte>(ref element);
    ref byte first = ref Unsafe.As<Cases.Node, byte>(ref element.Both.First);
    ref byte last = ref Unsafe.As<Cases.Node, byte>(ref element.Both.Last);
    if (IntPtr.Size != 8 || Unsafe.SizeOf<Cases.Links>() != 16 ||
        Unsafe.SizeOf<Cases.Nested>() != 24 || Unsafe.SizeOf<Cases.Numbers>() != 24 ||
        Unsafe.ByteOffset(ref origin, ref Unsafe.As<long, byte>(ref element.Data)) != 0 ||
        Unsafe.ByteOffset(ref origin, ref first) != 8 || Unsafe.ByteOffset(ref origin, ref last) != 16)
        throw new InvalidOperationException("Unexpected physical array layout");
}

CheckLayout();

static void Check(Func<int, int> call, int x, int expected)
{
    if (call(x) != expected || call(x) != expected)
        throw new InvalidOperationException(call.Method.Name);
    Console.WriteLine($"{call.Method.Name} {x} {expected}");
}

foreach (int x in new[] { 17, -4 })
{
    Check(Cases.Four, x, x + 25);
    Check(Cases.Eight, x, x + 27);
    Check(Cases.Ten, x, x + 28);
    Check(Cases.Numeric, x, x + 8);
    Check(Cases.RecursiveFields, x, x + 9);
    Check(Cases.Empty, x, x);
    Check(Cases.Left, x, x + 8);
    Check(Cases.Right, x, x + 9);
    Check(Cases.SplitLeft, x, x + 19);
    Check(Cases.SplitRight, x, x + 19);
    Check(Cases.PureLeft, x, x + 17);
    Check(Cases.PureRight, x, x + 17);
    Check(Cases.Lifetime, x, x + ((x & 1) != 0 ? 7 : 11));
}
