using System;
using System.Runtime.CompilerServices;

internal class WeakNode
{
    internal int Value;
    internal WeakNode(int x) => Value = x;
}

internal sealed class ChildNode : WeakNode
{
    internal ChildNode(int x) : base(x) { }
}

internal sealed class SavedNode : WeakNode
{
    internal static SavedNode Saved;
    internal static int Runs;

    internal SavedNode(int x) : base(x) { }

    ~SavedNode()
    {
        ++Runs;
        Saved = this;
    }
}

public static class WeakLocalCases
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<WeakNode> Expiring(int x)
    {
        var target = new ChildNode(x);
        var weak = new WeakReference<WeakNode>(target, x < 0);
        GC.Collect();
        if (!weak.TryGetTarget(out var seen) || seen != target || seen.Value != x)
            throw new InvalidOperationException();
        GC.KeepAlive(target);
        return weak;
    }

    public static int RebindAfterExpiry(int x)
    {
        var weak = Expiring(x);
        GC.Collect();
        WeakNode seen = new WeakNode(x);
        int flags = !weak.TryGetTarget(out seen) && seen == null ? 1 : 0;
        var next = new ChildNode(~x);
        weak.SetTarget(next);
        GC.Collect();
        if (weak.TryGetTarget(out seen) && seen == next && seen.Value == ~x) flags |= 2;
        weak.SetTarget(null);
        if (!weak.TryGetTarget(out seen) && seen == null) flags |= 4;
        GC.KeepAlive(next);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadArgument(WeakReference<WeakNode> weak, WeakNode output, int x)
    {
        if (!weak.TryGetTarget(out output)) return output == null ? 2 : 0;
        GC.Collect();
        return output.Value == x ? 1 : 0;
    }

    public static int AliasAndArgument(int x)
    {
        var weak = new WeakReference<WeakNode>(null);
        var alias = weak;
        int flags = ReadArgument(alias, new WeakNode(x), x);
        var first = new WeakNode(x);
        var second = new ChildNode(~x);
        weak.SetTarget(first);
        flags |= ReadArgument(alias, null, x);
        alias.SetTarget(second);
        if (weak.TryGetTarget(out var result) && result == second) flags |= 4;
        GC.KeepAlive(first);
        GC.KeepAlive(second);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Install(WeakReference<WeakNode> early, WeakReference<SavedNode> late, int x)
    {
        var target = new SavedNode(x);
        early.SetTarget(target);
        late.SetTarget(target);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Release(WeakReference<SavedNode> weak, int x)
    {
        bool seen = weak.TryGetTarget(out var value) && value == SavedNode.Saved && value.Value == x;
        SavedNode.Saved = null;
        return seen ? 2 : 0;
    }

    public static int ShortAndLong(int x)
    {
        SavedNode.Runs = 0;
        var early = new WeakReference<WeakNode>(null, false);
        var late = new WeakReference<SavedNode>(null, true);
        Install(early, late, x);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        int flags = !early.TryGetTarget(out var gone) && gone == null && SavedNode.Runs == 1 ? 1 : 0;
        flags |= Release(late, x);
        GC.Collect();
        if (!late.TryGetTarget(out var cleared) && cleared == null && SavedNode.Runs == 1) flags |= 4;
        return x ^ flags;
    }

    // Keep a fresh last descriptor alive over each GC. Reclaiming only a
    // dead suffix would still strand every discarded wrapper in the middle.
    public static int WrapperTurnover(int x)
    {
        var target = new object();
        var first = new WeakReference<object>(target, true);
        for (int batch = 0; batch < 32; ++batch)
        {
            for (int i = 0; i < 2048; ++i)
                _ = new WeakReference<object>(null);
            var last = new WeakReference<object>(target);
            GC.Collect();
            if (!last.TryGetTarget(out var seen) || seen != target) return ~x;
        }
        if (!first.TryGetTarget(out var original) || original != target) return ~x;
        GC.KeepAlive(target);
        return x;
    }

    private static WeakNode held;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Publish(WeakReference<WeakNode> weak, int x)
    {
        held = new ChildNode(x);
        weak.SetTarget(held);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadAndDrop(WeakReference<WeakNode> weak, int x)
    {
        if (!weak.TryGetTarget(out var value)) return 0;
        held = null;
        // Only the out slot on this activation now keeps the object alive.
        GC.Collect();
        bool same = value.Value == x && weak.TryGetTarget(out var second) && second == value;
        GC.KeepAlive(value);
        return same ? 1 : 0;
    }

    public static int SoleOutputRoot(int x)
    {
        var weak = new WeakReference<WeakNode>(null, x < 0);
        Publish(weak, x);
        int flags = ReadAndDrop(weak, x);
        GC.Collect();
        if (!weak.TryGetTarget(out var gone) && gone == null) flags |= 2;
        return x ^ flags;
    }
}
