extern alias Twin;

using System;
using Remote;
using Other = Twin::Remote.Kernel;

class Local : Kernel
{
    public Local(int x) : base(x + 13) { }

    public override int Score(int x) => base.Score(x ^ 9) + 83;

    public int StartDirect(int x)
    {
        Kernel self = this;
        int a = base.Score(x);
        int b = self.Score(x + 2);
        var f = new Func<int, int>(self.Score);
        return a * 11 + b * 7 - f(x + 3);
    }

    public int StartAddress(int x)
    {
        Kernel self = this;
        var f = new Func<int, int>(self.Score);
        int a = base.Score(x);
        int b = self.Score(x + 2);
        return a * 11 + b * 7 - f(x + 3);
    }

    public int StartVirtual(int x)
    {
        Kernel self = this;
        int b = self.Score(x + 2);
        var f = new Func<int, int>(self.Score);
        int a = base.Score(x);
        return a * 11 + b * 7 - f(x + 3);
    }

    public int StartDirectAddress(int x)
    {
        Kernel self = this;
        int a = base.Score(x);
        var f = new Func<int, int>(self.Score);
        int b = self.Score(x + 2);
        return a * 11 + b * 7 - f(x + 3);
    }

    public int StartAddressVirtual(int x)
    {
        Kernel self = this;
        var f = new Func<int, int>(self.Score);
        int b = self.Score(x + 2);
        int a = base.Score(x);
        return a * 11 + b * 7 - f(x + 3);
    }

    public int StartVirtualDirect(int x)
    {
        Kernel self = this;
        int b = self.Score(x + 2);
        int a = base.Score(x);
        var f = new Func<int, int>(self.Score);
        return a * 11 + b * 7 - f(x + 3);
    }

    public int DirectOnly(int x) => base.Score(x);

    public int DirectAddress(int x)
    {
        Kernel self = this;
        var direct = new Func<int, int>(base.Score);
        var virtualMethod = new Func<int, int>(self.Score);
        return direct(x) * 7 + virtualMethod(x + 2) + self.Score(x);
    }
}

sealed class Child : Local
{
    public Child(int x) : base(x + 17) { }

    public override int Score(int x) => base.Score(x) - 19;
}

sealed class Split : Shadow
{
    public Split(int x) : base(x + 5) { }

    public override int Score(int x) => base.Score(x) - 119;
}

class LocalTask : TaskBase
{
    public LocalTask(int x) : base(x) { }

    public override int Change(int x) => x - Amount * 23;
}

sealed class SubTask : LocalTask
{
    public SubTask(int x) : base(x) { }

    public override int Change(int x) => base.Change(x) ^ 54;
    public int DirectChange(int x) => base.Change(x);
}

public static class DispatchOrder
{
    public static int DirectFirst(int x) => new Child(x).StartDirect(x);
    public static int AddressFirst(int x) => new Child(x).StartAddress(x);
    public static int VirtualFirst(int x) => new Child(x).StartVirtual(x);
    public static int DirectAddressVirtual(int x) => new Child(x).StartDirectAddress(x);
    public static int AddressVirtualDirect(int x) => new Child(x).StartAddressVirtual(x);
    public static int VirtualDirectAddress(int x) => new Child(x).StartVirtualDirect(x);
    public static int BaseAddress(int x) => new Local(x).DirectAddress(x);

    public static int RebindAfterCall(int x)
    {
        Kernel parent = new Kernel(x);
        int a = parent.Score(x + 5);
        var basis = new Func<int, int>(parent.Score);
        Kernel child = new Child(x);
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), child, basis.Method);
        return a * 7 + basis(x) - copy(x + 3);
    }

    public static int RebindAfterAddress(int x)
    {
        Kernel parent = new Kernel(x);
        var basis = new Func<int, int>(parent.Score);
        int a = parent.Score(x + 5);
        Kernel child = new Child(x);
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), child, basis.Method);
        return a * 7 + basis(x) - copy(x + 3);
    }

    public static int Hidden(int x)
    {
        Shadow split = new Split(x);
        Kernel root = split;
        var oldSlot = new Func<int, int>(root.Score);
        var newSlot = new Func<int, int>(split.Score);
        return oldSlot(x) * 7 - newSlot(x) + root.Score(x + 2) - split.Score(x + 3);
    }

    public static int RebindHidden(int x)
    {
        Kernel parent = new Hot(x);
        Shadow other = new Shadow(x);
        var oldSlot = new Func<int, int>(parent.Score);
        var newSlot = new Func<int, int>(other.Score);
        var receiver = new Split(x);
        var a = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), receiver, oldSlot.Method);
        var b = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), receiver, newSlot.Method);
        int rejected = Delegate.CreateDelegate(typeof(Func<int, int>), new Child(x), oldSlot.Method, false)
            == null ? 37 : -37;
        return a(x + 3) * 13 - b(x + 5) + rejected;
    }

    public static int TwinOnly(int x)
    {
        var other = new Other(x);
        var f = new Func<int, int>(other.Score);
        return f(x + 7) * 17 - other.Score(x);
    }

    public static int Alias(int x)
    {
        var left = new Kernel(x);
        var right = new Other(x);
        var a = new Func<int, int>(left.Score);
        var b = new Func<int, int>(right.Score);
        int bits = (a.Method != b.Method ? 1 : 0) |
                   (a.Method.MetadataToken == b.Method.MetadataToken ? 2 : 0);
        return a(x) * 7 + b(x) - left.Score(x + 5) + right.Score(x + 3) + bits;
    }

    private static TaskBase Choose(int x)
    {
        if ((x & 1) == 0) return new LocalTask(x);
        return new RemoteTask(x);
    }

    public static int AbstractFirst(int x)
    {
        TaskBase task = Choose(x);
        var f = new Func<int, int>(task.Change);
        int direct = task.Change(x);
        GC.Collect();
        return f(x + 2) + direct * 3 - task.Walk(x + 5);
    }

    public static int AbstractLast(int x)
    {
        TaskBase task = Choose(x);
        int direct = task.Change(x);
        var f = new Func<int, int>(task.Change);
        GC.Collect();
        return f(x + 2) + direct * 3 - task.Walk(x + 5);
    }

    private static Func<int, int>? saved;

    public static int KeepImported(int x)
    {
        Kernel parent = new Kernel(x);
        saved = new Func<int, int>(parent.Score);
        return saved(x);
    }

    public static int RebindImported(int x)
    {
        GC.Collect();
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new Child(x), saved!.Method);
        return copy(x + 2) + saved(x);
    }

    public static int RestoreAfterDirect(int x)
    {
        var child = new Child(x);
        int a = child.DirectOnly(x);
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), child, saved!.Method);
        return copy(x + 5) + saved(x) - a;
    }

    public static int RestoreAfterCall(int x)
    {
        Kernel child = new Child(x);
        int a = child.Score(x);
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), child, saved!.Method);
        return copy(x + 5) + saved(x) - a;
    }

    public static int KeepLocal(int x)
    {
        Kernel parent = new Local(x);
        saved = new Func<int, int>(parent.Score);
        return saved(x);
    }

    public static int RebindLocal(int x)
    {
        GC.Collect();
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new Child(x), saved!.Method);
        return copy(x + 3) - saved(x + 2);
    }

    public static int KeepAbstract(int x)
    {
        TaskBase task = new LocalTask(x);
        saved = new Func<int, int>(task.Change);
        return saved(x);
    }

    public static int RebindAbstract(int x)
    {
        GC.Collect();
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new SubTask(x), saved!.Method);
        return saved(x) * 13 + copy(x);
    }

    public static int RestoreLocalAfterDirect(int x)
    {
        var child = new SubTask(x);
        int ordinary = child.DirectChange(x);
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), child, saved!.Method);
        return ordinary * 7 - copy(x + 3) + saved(x);
    }

    public static int KeepForeignTask(int x)
    {
        TaskBase task = new RemoteTask(x);
        saved = new Func<int, int>(task.Change);
        return saved(x);
    }

    public static int RebindForeignTask(int x)
    {
        GC.Collect();
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new RemoteTask(x), saved!.Method);
        return saved(x) * 19 + copy(x);
    }

    private static Func<int, int>? twin;

    public static int KeepBoth(int x)
    {
        saved = new Func<int, int>(new Kernel(x).Score);
        twin = new Func<int, int>(new Other(x).Score);
        return saved(x) - twin(x);
    }

    public static int RebindBoth(int x)
    {
        GC.Collect();
        var a = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new Child(x), saved!.Method);
        var b = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new Other(x), twin!.Method);
        return a(x) * 13 + b(x) - saved(x) + twin(x);
    }

    private static TaskBase? Absent(int x) => x == 97 ? new SubTask(x) : null;

    public static int NullRecovery(int x)
    {
        try { return new Func<int, int>(Absent(x)!.Change)(x); }
        catch (NullReferenceException) { return new Func<int, int>(Choose(x).Change)(x + 7); }
    }

    public static int WrongReceiver(int x)
    {
        var basis = new Func<int, int>(new Kernel(x).Score);
        var wrong = new Other(x);
        int flags = Delegate.CreateDelegate(typeof(Func<int, int>), wrong, basis.Method, false) == null ? 1 : 0;
        try { Delegate.CreateDelegate(typeof(Func<int, int>), wrong, basis.Method); }
        catch (ArgumentException) { flags |= 2; }
        var recovered = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new Child(x), basis.Method);
        return recovered(x) + flags;
    }

    private static void Write(string name, Func<int, int> method)
    {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("DispatchOrder\t" + name + "\t" +
            string.Join("\t", Array.ConvertAll(values, method.Invoke)));
    }

    public static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Shapes.Show();
            return;
        }
        Console.WriteLine(Environment.Version);
        Write(nameof(DirectFirst), DirectFirst);
        Write(nameof(AddressFirst), AddressFirst);
        Write(nameof(VirtualFirst), VirtualFirst);
        Write(nameof(DirectAddressVirtual), DirectAddressVirtual);
        Write(nameof(AddressVirtualDirect), AddressVirtualDirect);
        Write(nameof(VirtualDirectAddress), VirtualDirectAddress);
        Write(nameof(BaseAddress), BaseAddress);
        Write(nameof(RebindAfterCall), RebindAfterCall);
        Write(nameof(RebindAfterAddress), RebindAfterAddress);
        Write(nameof(Hidden), Hidden);
        Write(nameof(RebindHidden), RebindHidden);
        Write(nameof(TwinOnly), TwinOnly);
        Write(nameof(Alias), Alias);
        Write(nameof(AbstractFirst), AbstractFirst);
        Write(nameof(AbstractLast), AbstractLast);
        Write(nameof(KeepImported), KeepImported);
        Write(nameof(RebindImported), RebindImported);
        Write(nameof(RestoreAfterDirect), RestoreAfterDirect);
        Write(nameof(RestoreAfterCall), RestoreAfterCall);
        Write(nameof(KeepLocal), KeepLocal);
        Write(nameof(RebindLocal), RebindLocal);
        Write(nameof(KeepAbstract), KeepAbstract);
        Write(nameof(RebindAbstract), RebindAbstract);
        Write(nameof(RestoreLocalAfterDirect), RestoreLocalAfterDirect);
        Write(nameof(KeepForeignTask), KeepForeignTask);
        Write(nameof(RebindForeignTask), RebindForeignTask);
        Write(nameof(KeepBoth), KeepBoth);
        Write(nameof(RebindBoth), RebindBoth);
        Write(nameof(NullRecovery), NullRecovery);
        Write(nameof(WrongReceiver), WrongReceiver);
    }
}
