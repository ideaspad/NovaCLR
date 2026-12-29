using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Security;
using Linked;

static class FramesOracle
{
    static int CallToken(MethodInfo caller)
    {
        byte[] il = caller.GetMethodBody().GetILAsByteArray();
        if (il.Length != 10 || !il.AsSpan(0, 5).SequenceEqual<byte>([0x03, 0x02, 0x04, 0x05, 0x28]) ||
            il[8] != 0x2b || il[9] != 0x2a)
            throw new InvalidDataException($"unexpected forwarding IL for {caller}");
        return BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(5));
    }

    static void Inspect()
    {
        MethodInfo relay = typeof(Entry).GetMethod("Relay", BindingFlags.NonPublic | BindingFlags.Static);
        MethodInfo forward = typeof(Caller<>).GetMethod("Forward");
        int pick = CallToken(relay);
        int take = CallToken(forward);
        foreach (var (t, u) in new[] { (typeof(double), typeof(long)), (typeof(long), typeof(double)),
                                       (typeof(int), typeof(long)) })
        {
            MethodInfo target = (MethodInfo)relay.Module.ResolveMethod(pick, [], [t, u]);
            if (target.DeclaringType != typeof(Leaf) || target.Name != "Pick" || target.ReturnType != u ||
                !target.GetGenericArguments().AsSpan().SequenceEqual([u, t]))
                throw new InvalidDataException($"wrong closed target {target}");
            Console.WriteLine($"Relay 0x{pick:X8} {t.Name} {u.Name} -> {target}");
            target = (MethodInfo)forward.Module.ResolveMethod(take, [t], [u]);
            if (target.DeclaringType != typeof(GenericOwner<>).MakeGenericType(u) || target.Name != "Take" ||
                target.ReturnType != t || !target.GetGenericArguments().AsSpan().SequenceEqual([t]))
                throw new InvalidDataException($"wrong closed target {target}");
            Console.WriteLine($"Forward 0x{take:X8} {t.Name} {u.Name} -> {target.DeclaringType}.{target}");
        }
        MethodInfo caller = typeof(Entry).GetMethod("Uncaught");
        MethodInfo origin = typeof(Leaf).GetMethod("Guard");
        if (caller.GetMethodBody().GetILAsByteArray()[1] != 0x28 ||
            origin.GetMethodBody().GetILAsByteArray()[2] != 0xd6)
            throw new InvalidDataException("unexpected call or add.ovf offset");
        Console.WriteLine($"Relay 0x{relay.MetadataToken:X8} IL_0004");
        Console.WriteLine($"Forward 0x{forward.MetadataToken:X8} IL_0004");
        Console.WriteLine($"Uncaught 0x{caller.MetadataToken:X8} IL_0001");
        Console.WriteLine($"Guard 0x{origin.MetadataToken:X8} IL_0002");
    }

    static void CheckBinding(Func<int, int> call)
    {
        try { call(7); }
        catch (FileNotFoundException e) when (
            e.FileName?.StartsWith("FrameLeaf, Version=1.0.0.0,", StringComparison.Ordinal) == true)
        {
            Console.WriteLine($"{call.Method.Name} {e.GetType().Name}");
            return;
        }
        throw new InvalidDataException($"unexpected binding for {call.Method.Name}");
    }

    // Keep direct FrameLeaf references out of Main. Missing and older leaf
    // checks must still reach the individual call sites before failing.
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    static void InspectStride()
    {
        var stride = typeof(Sizes<>).GetMethod("Stride");
        byte[] il = stride.GetMethodBody().GetILAsByteArray();
        Type Operand(int offset) => stride.Module.ResolveType(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset)));
        if (Operand(10) != typeof(nint) || Operand(23) != typeof(nuint))
            throw new InvalidDataException("unexpected native width types");
        Console.WriteLine(Convert.ToHexString(il));
        Console.WriteLine($"{typeof(Narrow).MetadataToken:X8} {typeof(Wide).MetadataToken:X8}");
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    static void TwinCases()
    {
        var left = typeof(Narrow);
        var right = typeof(Peer);
        if (left.Module != right.Module || left == right || Enum.GetUnderlyingType(left) != typeof(byte) ||
            Enum.GetUnderlyingType(right) != typeof(byte))
            throw new InvalidDataException("expected two separate byte enums");
        Console.WriteLine($"{left.MetadataToken:X8} {right.MetadataToken:X8}");
        static void Row(Func<int, int> call)
        {
            int[] values = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];
            Console.WriteLine($"{call.Method.Name} {string.Join(" ", Array.ConvertAll(values, x => call(x)))}");
        }
        Row(Twins.Same);
        try { Row(Twins.Mixed); }
        catch (VerificationException) { Console.WriteLine("Mixed VerificationException"); }
        Row(Twins.Same);
    }

    static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine($"{Environment.Version} width={IntPtr.Size}");
        if (args is ["twins"])
        {
            TwinCases();
            return;
        }
        if (args is ["stride"])
        {
            InspectStride();
            return;
        }
        if (args is ["sites"])
        {
            Inspect();
            return;
        }
        if (args is ["missing"] or ["lower"])
        {
            string path = Path.Combine(AppContext.BaseDirectory, "FrameLeaf.dll");
            if (args[0] == "lower")
            {
                var name = AssemblyName.GetAssemblyName(path);
                if (name.Name != "FrameLeaf" || name.Version != new Version(0, 9, 0, 0))
                    throw new InvalidDataException(name.FullName);
            }
            else if (File.Exists(path))
                throw new InvalidDataException("missing dependency test contains FrameLeaf");
            CheckBinding(Entry.Uncaught);
            CheckBinding(Entry.Direct);
            CheckBinding(Entry.Local);
            CheckBinding(Entry.LocalOwner);
            CheckBinding(Entry.Widths);
            return;
        }
        if (args.Length != 0)
        {
            if (args.Length != 1 || args[0] != "mismatch")
                throw new ArgumentException();
            try { Entry.Uncaught(-3); }
            catch (MissingMethodException) { Console.WriteLine("Uncaught MissingMethodException"); }
            try { Entry.Wide(-3); }
            catch (MissingMethodException) { Console.WriteLine("Wide MissingMethodException"); }
            try { Entry.Direct(-3); }
            catch (VerificationException) { Console.WriteLine("Direct VerificationException"); }
            try { Entry.Nested(-3); }
            catch (VerificationException) { Console.WriteLine("Nested VerificationException"); }
            try { Entry.Local(-3); }
            catch (VerificationException) { Console.WriteLine("Local VerificationException"); }
            try { Entry.Widths(-3); }
            catch (MissingMethodException) { Console.WriteLine("Widths MissingMethodException"); }
            Console.WriteLine($"WideUnsigned {Entry.WideUnsigned(-3)}");
            return;
        }

        int[] inputs = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];
        Console.WriteLine("Inputs " + string.Join(' ', inputs));
        Func<int, int>[] cases = [Entry.Caught, Entry.Uncaught, Entry.Signed, Entry.Unsigned,
                                  Entry.Wide, Entry.WideUnsigned, Entry.Direct, Entry.Nested, Entry.Swapped,
                                  Entry.Owner, Entry.OwnerRelay, Entry.OwnerEcho, Entry.Local, Entry.LocalOwner,
                                  Entry.Widths];
        foreach (var call in cases)
        {
            Console.Write(call.Method.Name);
            foreach (int x in inputs)
            {
                try { Console.Write($" {call(x)}"); }
                catch (OverflowException) { Console.Write(" OverflowException"); }
            }
            Console.WriteLine();
        }
    }
}
