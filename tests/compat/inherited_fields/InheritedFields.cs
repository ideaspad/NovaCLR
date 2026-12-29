using System;
using System.Runtime.CompilerServices;

public static class InheritedFields
{
    private sealed class Payload
    {
        public readonly int Number;
        public Payload(int number) => Number = number;
    }

    private abstract class Root
    {
        public readonly short Seed;
        public sbyte Code;
        public byte Count;
        public bool Flag;
        public Payload? Link;

        public Root Snapshot() => (Root)MemberwiseClone();

        protected Root(int input, ref bool state, out bool previous)
        {
            previous = state;
            Flag = state;
            state = !state;
            Seed = (short)input;
            Code = (sbyte)input;
            Count = (byte)~input;
            Link = new Payload(input);
        }
    }

    private class Branch : Root
    {
        public new ushort Code;
        public new char Count;
        public new bool Flag;
        public new Payload? Link;

        protected Branch(int input, ref bool state, out bool previous)
            : base(input, ref state, out previous)
        {
            Code = (ushort)~input;
            Count = (char)input;
            Flag = state;
            Link = new Payload(~input);
        }
    }

    private sealed class Leaf : Branch
    {
        public new byte Code;
        public new uint Count;
        public new bool Flag;
        public new Payload? Link;
        public short Copy;

        public Leaf(int input, ref bool state, out bool previous)
            : this(input, ref state, out previous, 17)
        {
            Copy = Seed;
            Count += 1;
        }

        private Leaf(int input, ref bool state, out bool previous, int delta)
            : base(input, ref state, out previous)
        {
            Code = (byte)(input + delta);
            Count = (uint)input;
            Flag = !state;
            Link = new Payload(input ^ delta);
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Leaf Make(int input)
    {
        bool flag = input < 0;
        return new Leaf(input, ref flag, out _);
    }

    public static int ConstructorChain(int input)
    {
        bool flag = input < 0;
        var leaf = new Leaf(input, ref flag, out bool previous);
        Branch branch = leaf;
        Root root = branch;
        int bits = previous == (input < 0) && flag != previous ? 1 : 0;
        if (root.Flag == previous && branch.Flag == flag && leaf.Flag == previous) bits |= 2;
        if (root.Seed == (short)input && leaf.Copy == root.Seed &&
            root.Code == (sbyte)input && root.Count == (byte)~input) bits |= 4;
        if (branch.Code == (ushort)~input && branch.Count == (char)input &&
            leaf.Code == (byte)(input + 17) && leaf.Count == (uint)(input + 1)) bits |= 8;
        return input ^ bits;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Change(Root root, Branch branch, int input)
    {
        root.Code = (sbyte)(input ^ 0x80);
        root.Count = (byte)(input + 0x123);
        branch.Code = (ushort)(input + 0x4567);
        branch.Count = (char)(input ^ 0xf000);
        root.Flag = !root.Flag;
    }

    public static int HiddenFields(int input)
    {
        var leaf = Make(input);
        Branch branch = leaf;
        Root root = branch;
        Change(root, branch, input);
        GC.Collect();
        int bits = root.Code == (sbyte)(input ^ 0x80) && root.Count == (byte)(input + 0x123) ? 1 : 0;
        if (branch.Code == (ushort)(input + 0x4567) && branch.Count == (char)(input ^ 0xf000)) bits |= 2;
        if (leaf.Code == (byte)(input + 17) && leaf.Count == (uint)(input + 1) &&
            root.Flag == branch.Flag && root.Flag != leaf.Flag) bits |= 4;
        if (root.Link!.Number == input && branch.Link!.Number == ~input &&
            leaf.Link!.Number == (input ^ 17)) bits |= 8;
        return input ^ bits;
    }

    public static int ShallowCopy(int input)
    {
        Leaf original = Make(input);
        Root parent = original;
        Branch middle = original;
        var copy = (Leaf)parent.Snapshot();
        Root baseCopy = copy;
        Branch middleCopy = copy;
        int bits = copy != original && baseCopy.Seed == parent.Seed && baseCopy.Code == parent.Code ? 1 : 0;
        if (copy.Link == original.Link && middleCopy.Link == middle.Link && baseCopy.Link == parent.Link) bits |= 2;
        Change(baseCopy, middleCopy, ~input);
        copy.Link = null;
        GC.Collect();
        if (baseCopy.Flag != parent.Flag && parent.Code == (sbyte)input && middle.Count == (char)input) bits |= 4;
        if (original.Link!.Number == (input ^ 17) && copy.Code == original.Code && copy.Count == original.Count &&
            baseCopy.Link!.Number == input && middleCopy.Link!.Number == ~input) bits |= 8;
        return input ^ bits;
    }

    public static int ShortWrite(int input)
    {
        var leaf = Make(input);
        leaf.Copy = (short)(input ^ 0x8000);
        int bits = leaf.Copy == (short)(input ^ 0x8000) ? 1 : 0;
        if (leaf.Seed == (short)input) bits |= 2;
        if (leaf.Code == (byte)(input + 17) && leaf.Count == (uint)(input + 1)) bits |= 4;
        if (leaf.Link!.Number == (input ^ 17)) bits |= 8;
        return input ^ bits;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CollectAlias(ref bool flag, WeakReference root, WeakReference branch, WeakReference leaf)
    {
        GC.Collect();
        int bits = root.IsAlive && !branch.IsAlive && leaf.IsAlive ? 1 : 0;
        flag = !flag;
        GC.Collect();
        if (root.IsAlive && !branch.IsAlive && leaf.IsAlive) bits |= 2;
        return bits;
    }

    // Isolate temporary Payload references from the frame that collects.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference WatchRoot(Root root) => new WeakReference(root.Link);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference DetachBranch(Branch branch)
    {
        var watch = new WeakReference(branch.Link);
        branch.Link = null;
        return watch;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference WatchLeaf(Leaf leaf) => new WeakReference(leaf.Link);

    private static int observed;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Watch(int input)
    {
        Leaf leaf = Make(input);
        var a = WatchRoot(leaf);
        var b = DetachBranch(leaf);
        var c = WatchLeaf(leaf);
        Root root = leaf;
        ref bool flag = ref root.Flag;
        root = null!;
        leaf = null!;
        observed = CollectAlias(ref flag, a, b, c);
        if (flag != (input < 0)) observed |= 4;
        return input < 0 ? c : a;
    }

    public static int AssociatedRoots(int input)
    {
        WeakReference watch = Watch(input);
        GC.Collect();
        return input ^ (!watch.IsAlive ? observed | 8 : observed);
    }

    public static int NullFields(int input)
    {
        Root? root = null;
        Leaf? leaf = null;
        int bits = 0;
        try { _ = root!.Code; }
        catch (NullReferenceException) { bits |= 1; }
        try { leaf!.Code = (byte)input; }
        catch (NullReferenceException) { bits |= 2; }
        Root active = Make(input);
        Change(active, Make(input), input);
        if (active.Code == (sbyte)(input ^ 0x80)) bits |= 4;
        if (active.Link!.Number == input) bits |= 8;
        return input ^ bits;
    }

    private static void Write(string name, Func<int, int> method)
    {
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        Console.WriteLine("InheritedFields\t" + name + "\t" +
            string.Join("\t", Array.ConvertAll(inputs, method.Invoke)));
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(ConstructorChain), ConstructorChain);
        Write(nameof(HiddenFields), HiddenFields);
        Write(nameof(ShallowCopy), ShallowCopy);
        Write(nameof(ShortWrite), ShortWrite);
        Write(nameof(AssociatedRoots), AssociatedRoots);
        Write(nameof(NullFields), NullFields);
    }
}
