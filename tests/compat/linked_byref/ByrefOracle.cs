using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using Borrow;

static class ByrefOracle
{
    static readonly Func<int, int>[] Methods = [
        Entry.Direct, Entry.Argument, Entry.Local, Entry.Aliased, Entry.ReadOnlyAlias,
        Entry.Element, Entry.OutElement, Entry.Nested, Entry.Caught, Entry.Uncaught, Entry.LocationAlias,
        Entry.UnsignedAlias, Entry.WideSigned, Entry.WideUnsigned, Entry.MixedAlias, Entry.FilterRoot, Entry.Returned
    ];

    static readonly int[] Inputs = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];

    static void Site(Type owner, string name, byte opcode, MethodInfo target = null)
    {
        var method = owner.GetMethod(name);
        var code = method.GetMethodBody().GetILAsByteArray();
        int offset = Array.IndexOf(code, opcode);
        if (offset < 0 || offset != Array.LastIndexOf(code, opcode))
            throw new InvalidOperationException(name);
        if (target != null && method.Module.ResolveMethod(BitConverter.ToInt32(code, offset + 1)) != target)
            throw new InvalidOperationException(name);
        Console.WriteLine($"{name} 0x{method.MetadataToken:X8} IL_{offset:X4}");
    }

    static void Inspect()
    {
        foreach (var owner in new[] { typeof(Middle), typeof(Leaf) })
        {
            var edit = owner.GetMethod(nameof(Leaf.Edit));
            var args = edit.GetParameters();
            if (args.Length != 3 || edit.ReturnType != typeof(void) || !edit.IsStatic)
                throw new InvalidOperationException(owner.Name);
            for (int i = 0; i < args.Length; ++i)
                if (args[i].ParameterType != typeof(int).MakeByRefType() ||
                    args[i].IsOut != (i == 1) || args[i].IsIn != (i == 2))
                    throw new InvalidOperationException(args[i].Name);
            var location = owner.GetMethod(nameof(Leaf.Location));
            var other = location.GetParameters()[1];
            if (!other.IsIn || other.IsOut || other.ParameterType != typeof(int).MakeByRefType() ||
                !other.IsDefined(typeof(System.Runtime.CompilerServices.RequiresLocationAttribute)) ||
                location.ReturnParameter.IsDefined(typeof(System.Diagnostics.CodeAnalysis.NotNullAttribute))
                    != (owner == typeof(Leaf)))
                throw new InvalidOperationException(owner.Name + ".Location");
            var unsigned = owner.GetMethod(nameof(Leaf.Unsigned)).GetParameters();
            if (unsigned.Length != 3) throw new InvalidOperationException(owner.Name + ".Unsigned");
            for (int i = 0; i < unsigned.Length; ++i)
                if (unsigned[i].ParameterType != typeof(uint).MakeByRefType() ||
                    unsigned[i].IsOut != (i == 1) || unsigned[i].IsIn != (i == 2))
                    throw new InvalidOperationException(unsigned[i].Name);
            var mixed = owner.GetMethod(nameof(Leaf.Mixed));
            var signed = typeof(long).MakeByRefType();
            var unsigned64 = typeof(ulong).MakeByRefType();
            if (mixed == null || !mixed.IsStatic || mixed.ReturnType != typeof(ulong) ||
                mixed.GetParameters() is not [var slot, var history, var view, var peer] ||
                slot.ParameterType != signed || slot.IsIn || slot.IsOut ||
                history.ParameterType != unsigned64 || history.IsIn || !history.IsOut ||
                view.ParameterType != signed || !view.IsIn || view.IsOut ||
                peer.ParameterType != unsigned64 || peer.IsIn || peer.IsOut)
                throw new InvalidOperationException(owner.Name + ".Mixed");
            foreach (Type element in new[] { typeof(long), typeof(ulong) })
            {
                var address = element.MakeByRefType();
                var wide = owner.GetMethod(nameof(Leaf.Wide), new[] { address, address, address });
                if (wide == null || !wide.IsStatic || wide.ReturnType != element)
                    throw new InvalidOperationException(owner.Name + ".Wide");
                var parameters = wide.GetParameters();
                for (int i = 0; i < 3; ++i)
                    if (parameters[i].IsOut != (i == 1) || parameters[i].IsIn != (i == 2))
                        throw new InvalidOperationException(parameters[i].Name);
            }
        }
        var forwarding = typeof(Middle).GetMethod(nameof(Middle.Edit)).GetMethodBody().GetILAsByteArray();
        if (forwarding is not [0x02, 0x03, 0x04, 0x28, _, _, _, _, 0x2a])
            throw new InvalidOperationException(nameof(Middle.Edit));
        Site(typeof(Middle), nameof(Middle.Edit), 0x28, typeof(Leaf).GetMethod(nameof(Leaf.Edit)));
        Site(typeof(Middle), nameof(Middle.Pair), 0x28, typeof(Leaf).GetMethod(nameof(Leaf.Pair)));
        Site(typeof(Entry), nameof(Entry.Uncaught), 0x28, typeof(Middle).GetMethod(nameof(Middle.Fault)));
        Site(typeof(Leaf), nameof(Leaf.Fault), 0xd6);
    }

    static void Bodies()
    {
        const BindingFlags flags = BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly;
        foreach (var owner in new[] { typeof(Entry), typeof(Middle), typeof(Leaf) })
        {
            foreach (var method in owner.GetMethods(flags))
            {
                byte[] code = method.GetMethodBody().GetILAsByteArray();
                string name = method.Name == "Wide" ? "Wide" + method.ReturnType.Name : method.Name;
                Console.WriteLine($"{owner.Name}.{name} 0x{method.MetadataToken:X8} {Convert.ToHexString(code)}");
            }
        }
    }

    static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine($"{Environment.Version} width={IntPtr.Size}");
        if (args is ["sites"])
        {
            Inspect();
            return;
        }
        if (args is ["bodies"])
        {
            Bodies();
            return;
        }
        if (args is ["mismatch"] or ["missing"])
        {
            Func<int, int>[] controls = args[0] == "mismatch"
                ? [Entry.Local, Entry.Aliased, Entry.OutElement, Entry.Nested, Entry.UnsignedAlias,
                   Entry.WideSigned, Entry.WideUnsigned, Entry.MixedAlias, Entry.Argument]
                : [Entry.Direct, Entry.Uncaught, Entry.Local];
            foreach (var method in controls)
            {
                Console.Write(method.Method.Name + " ");
                try { Console.WriteLine(method(-3)); }
                catch (MissingMethodException) when (args[0] == "mismatch")
                {
                    Console.WriteLine(nameof(MissingMethodException));
                }
                catch (FileNotFoundException e) when (args[0] == "missing" &&
                    e.FileName?.StartsWith("ByrefLeaf, Version=1.0.0.0,", StringComparison.Ordinal) == true)
                {
                    Console.WriteLine(nameof(FileNotFoundException));
                }
            }
            return;
        }
        if (args.Length != 0)
            throw new ArgumentException();
        Console.WriteLine("Inputs " + string.Join(" ", Inputs));
        foreach (var method in Methods)
        {
            Console.Write(method.Method.Name);
            foreach (int input in Inputs)
            {
                try { Console.Write(" " + method(input)); }
                catch (OverflowException) { Console.Write(" OverflowException"); }
            }
            Console.WriteLine();
        }
    }
}
