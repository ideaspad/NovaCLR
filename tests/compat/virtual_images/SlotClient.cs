extern alias Twin;

using System;
using Remote;
using Other = Twin::Remote.Kernel;

// Keep this method's RID equal to Remote.Kernel.Score(int) in both DLLs.
// A newslot must not replace the older slot solely because those RIDs match.
class LocalShadow : Hot
{
    public LocalShadow(int x) : base(x) { }

    public new virtual int Score(int x) => Seed - x - 193;
}

sealed class LocalSplit : LocalShadow
{
    public LocalSplit(int x) : base(x) { }

    public override int Score(int x) => base.Score(x) * 17;
}

sealed class Late : Hot
{
    public int Bias;

    public Late(int x) : base(x) => Bias = x + 43;

    public sealed override int Score(int x) => base.Score(x) - Bias;
    public override int Score(long x) => (int)x + Bias;
    public override int Relay(int x) => base.Relay(x) ^ (Bias + 6);
}

sealed class Split : Shadow
{
    public Split(int x) : base(x) { }

    public override int Score(int x) => base.Score(x) - 73;
    public override int Score(long x) => base.Score(x) + 5;
}

sealed class Mirror : Other
{
    public Mirror(int x) : base(x) { }

    public override int Score(int x) => base.Score(x) ^ 29;
}

sealed class LocalTask : TaskBase
{
    public LocalTask(int x) : base(x) { }

    public override int Change(int x) => x + Amount * 11;
}

public static class SlotClient
{
    public static int Original(int x)
    {
        Kernel k = new Kernel(x);
        return k.Score(x + 1) ^ k.Score((long)x);
    }

    public static int External(int x)
    {
        Kernel k = new Hot(x);
        k.Seed += 37;
        return k.Probe(x + 4) ^ k.Score(x);
    }

    public static int Override(int x)
    {
        Kernel k = new Late(x);
        k.Seed = x + 11;
        return k.Score(x + 3) + k.Score((long)x + 1);
    }

    public static int Nested(int x)
    {
        Kernel k = new Late(x);
        return k.Probe(x - 7) + k.Relay(x);
    }

    public static int NewSlot(int x)
    {
        Shadow s = new Split(x);
        Kernel b = s;
        return s.Score(x) + b.Score(x) * 3 - b.Score((long)x);
    }

    public static int NewNested(int x)
    {
        Shadow s = new Split(x);
        return s.ProbeNew(x);
    }

    public static int Sealed(int x)
    {
        Kernel b = new Frozen(x);
        return b.Score(x) ^ b.Relay(x);
    }

    public static int Alias(int x)
    {
        Kernel a = new Late(x);
        Other b = new Mirror(x);
        return a.Score(x) + b.Score(x) * 7;
    }

    public static int AliasNested(int x)
    {
        Kernel a = new Hot(x);
        Other b = new Mirror(x);
        return a.Probe(x + 3) - b.Probe(x + 3);
    }

    public static int EqualRid(int x)
    {
        LocalShadow hidden = new LocalSplit(x);
        Kernel original = hidden;
        return original.Score(x) * 3 + hidden.Score(x) - original.Probe(x);
    }

    private static Kernel Select(int x)
    {
        if (x == 0) return new Kernel(x);
        if (x == 1) return new Hot(x);
        if (x == -1) return new Split(x);
        if (x < 0) return new Late(x);
        return new Frozen(x);
    }

    public static int Varying(int x)
    {
        Kernel receiver = Select(x);
        receiver.Seed += 73;
        return receiver.Score(x) + receiver.Relay(x + 3) - receiver.Probe(x);
    }

    private static Kernel? saved;

    public static int Save(int x)
    {
        Kernel receiver = Select(x);
        saved = receiver;
        return receiver.Score(x);
    }

    public static int Restore(int x)
    {
        GC.Collect();
        return saved!.Probe(x) ^ saved.Score(x);
    }

    private static Kernel? Absent(int x) => x == 9 ? new Late(x) : null;

    public static int Null(int x)
    {
        try { return Absent(x)!.Score(x); }
        catch (NullReferenceException) { return x ^ 109; }
    }

    private static TaskBase ChooseTask(int x) => x < 0 ? new RemoteTask(x) : new LocalTask(x);

    public static int Abstract(int x)
    {
        TaskBase task = ChooseTask(x);
        task.Amount += 23;
        return task.Change(x ^ 67);
    }

    public static int AbstractNested(int x)
    {
        TaskBase task = ChooseTask(x);
        return task.Walk(x);
    }

    private static void Write(string name, Func<int, int> method)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("SlotClient\t" + name + "\t" +
            string.Join("\t", Array.ConvertAll(inputs, method.Invoke)));
    }

    public static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Mutations.Write(args[0]);
            return;
        }
        Mutations.CheckSlots();
        Console.WriteLine(Environment.Version);
        Write(nameof(Original), Original);
        Write(nameof(External), External);
        Write(nameof(Override), Override);
        Write(nameof(Nested), Nested);
        Write(nameof(NewSlot), NewSlot);
        Write(nameof(NewNested), NewNested);
        Write(nameof(Sealed), Sealed);
        Write(nameof(Alias), Alias);
        Write(nameof(AliasNested), AliasNested);
        Write(nameof(EqualRid), EqualRid);
        Write(nameof(Varying), Varying);
        Write(nameof(Save), Save);
        Write(nameof(Restore), Restore);
        Write(nameof(Null), Null);
        Write(nameof(Abstract), Abstract);
        Write(nameof(AbstractNested), AbstractNested);
    }
}
