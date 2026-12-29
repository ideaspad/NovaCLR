using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static partial class Retention
{
    private struct FlagLeaf
    {
        public Owner? Link;
        public int Ticket;
        public bool Active;
        public bool Other;

        public FlagLeaf(Owner link, int ticket, bool selected)
        {
            Link = link;
            Ticket = ticket;
            Active = selected;
            Other = !selected;
        }
    }

    private struct Branch
    {
        public FlagLeaf Left;
        public FlagLeaf Right;
    }

    private struct Tree
    {
        public Branch Fields;
        public int Label;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Tree MakeTree(int input)
    {
        Tree tree = default;
        tree.Label = input;
        tree.Fields.Left = new FlagLeaf(MakeFlag(true), input, input < 0);
        tree.Fields.Right = new FlagLeaf(MakeFlag(false), ~input, input >= 0);
        return tree;
    }

    public static int NestedFlags(int input)
    {
        bool selected = input < 0;
        Tree tree = MakeTree(input);
        Tree copy = tree;
        ref bool flag = ref tree.Fields.Left.Active;
        int bits = ChangeFlag(ref flag, selected);
        if (tree.Fields.Left.Active != selected && copy.Fields.Left.Active == selected &&
            tree.Fields.Left.Other != selected && tree.Fields.Right.Active != selected) bits |= 4;
        if (tree.Label == input && tree.Fields.Left.Ticket == input && tree.Fields.Right.Ticket == ~input &&
            tree.Fields.Left.Link!.FailLoad && !tree.Fields.Right.Link!.FailLoad) bits |= 8;
        return input ^ bits;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Tree[] FlagArray(int input)
    {
        var trees = new Tree[1];
        trees[0] = MakeTree(input);
        return trees;
    }

    public static int ArrayFlagRoot(int input)
    {
        ref bool flag = ref FlagArray(input)[0].Fields.Right.Other;
        return input ^ ForwardFlag(ref flag, ref flag, input < 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference WatchTree(int input)
    {
        Tree[] trees = FlagArray(input);
        var watch = new WeakReference(trees[0].Fields.Left.Link!);
        ref bool flag = ref trees[0].Fields.Right.Other;
        trees = null!;
        if (ForwardFlag(ref flag, ref flag, input < 0) == 15) notifications |= 1;
        if (watch.IsAlive) notifications |= 2;
        Collect();
        if (watch.IsAlive && flag == (input < 0)) notifications |= 4;
        return watch;
    }

    public static int NestedFlagLifetime(int input)
    {
        notifications = 0;
        var watch = WatchTree(input);
        Collect();
        Collect();
        if (!watch.IsAlive) notifications |= 8;
        return input ^ notifications;
    }

    public static int ReplaceFlags(int input)
    {
        var tree = MakeTree(input);
        ref bool alias = ref tree.Fields.Left.Active;
        tree.Fields.Left = tree.Fields.Right;
        int bits = ReadFlag(in alias) == (input >= 0) ? 1 : 0;
        if (tree.Fields.Left.Ticket == ~input && !tree.Fields.Left.Link!.FailLoad) bits |= 2;
        SetFlag(out alias, input < 0);
        if (tree.Fields.Left.Active != tree.Fields.Right.Active) bits |= 4;
        tree.Fields = MakeTree(~input).Fields;
        if (alias == (input >= 0) && tree.Fields.Left.Link!.FailLoad) bits |= 8;
        return input ^ bits;
    }

    [StructLayout(LayoutKind.Explicit)]
    private struct Packed
    {
        [FieldOffset(0)] public int Word;
        [FieldOffset(0)] public bool Low;
        [FieldOffset(1)] public bool Next;
    }

    public static int PackedFlags(int input)
    {
        Packed value = default;
        value.Word = input;
        SetFlag(out value.Low, true);
        int bits = value.Word == ((input & ~255) | 1) ? 1 : 0;
        SetFlag(out value.Next, false);
        if (value.Word == ((input & ~65535) | 1)) bits |= 2;
        value.Low = false;
        value.Next = true;
        if (value.Word == ((input & ~65535) | 256)) bits |= 4;
        if (ReadFlag(in value.Next) && !ReadFlag(in value.Low)) bits |= 8;
        return input ^ bits;
    }

    private sealed class FlagRelay
    {
        public readonly bool Saved;

        public FlagRelay(ref bool target, in bool source, out bool previous)
        {
            Saved = target;
            Collect();
            target = source;
            previous = Saved;
        }
    }

    private struct FlagEdit
    {
        public readonly bool Saved;

        public FlagEdit(in bool source, out bool previous, ref bool target)
        {
            Saved = target;
            Collect();
            target = source;
            previous = Saved;
        }
    }

    public static int ClassFlagConstructor(int input)
    {
        bool selected = input < 0;
        var first = MakeFlag(selected);
        var second = MakeFlag(!selected);
        var relay = new FlagRelay(ref first.FailLoad, in second.FailLoad, out bool previous);
        int bits = first.FailLoad != selected ? 1 : 0;
        if (second.FailLoad != selected) bits |= 2;
        if (previous == selected) bits |= 4;
        if (ReadFlag(in relay.Saved) == selected) bits |= 8;
        return input ^ bits;
    }

    public static int StructFlagConstructor(int input)
    {
        bool selected = input < 0;
        Tree tree = MakeTree(input);
        tree.Fields.Right.Other = !selected;
        var edit = new FlagEdit(in tree.Fields.Left.Other, out tree.Fields.Right.Other,
                                ref tree.Fields.Left.Active);
        int bits = tree.Fields.Left.Active != selected ? 1 : 0;
        if (tree.Fields.Left.Other != selected) bits |= 2;
        if (tree.Fields.Right.Other == selected) bits |= 4;
        if (ReadFlag(in edit.Saved) == selected) bits |= 8;
        return input ^ bits;
    }
}
