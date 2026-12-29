using System;

namespace ArrayBorrow;

public interface IReader
{
    int Read();
}

public interface IProbe : IReader
{
    int Probe();
}

public class Parent : IProbe
{
    public virtual int Read() => 7;
    public int Probe() => Read() + 1;
}

public class Child : Parent
{
    public override int Read() => 13;
}

public class Other : Parent
{
    public override int Read() => 21;
}

public class Explicit : IReader
{
    int IReader.Read() => 31;
}

public sealed class Cells
{
    public IReader[] Readers;
    public Parent[] Parents;
}

public struct Handle
{
    public Parent Current;
}

public static class Cases
{
    private static int Observe(in Parent entry)
    {
        GC.Collect();
        return entry.Read();
    }

    private static void Write(ref Parent entry, Parent next)
    {
        GC.Collect();
        entry = next;
    }

    private static void Assign(out IReader entry, IReader next)
    {
        GC.Collect();
        entry = next;
    }

    private static void Replace(ref IReader entry, IReader next)
    {
        GC.Collect();
        entry = next;
    }

    private static int Inspect(in IReader entry) => entry.Read();

    private static void ReplaceObject(ref object entry, object next)
    {
        GC.Collect();
        entry = next;
    }

    private static bool Same(in object entry, object expected)
    {
        GC.Collect();
        return ReferenceEquals(entry, expected);
    }

    public static int Dispatch(int x)
    {
        var cells = new Cells();
        cells.Parents = new Child[] { new Child(), new Child() };
        cells.Readers = cells.Parents;
        IProbe[] items = (IProbe[])cells.Readers;
        int flags = cells.Readers[0].Read() == 13 && items[1].Probe() == 14 ? 1 : 0;
        try { cells.Readers[0] = new Other(); }
        catch (ArrayTypeMismatchException) { flags |= 2; }
        GC.Collect();
        if (cells.Parents[0].Read() == 13 && items is Child[]) flags |= 4;
        if (ReferenceEquals(cells.Parents, cells.Readers) && items is not Other[]) flags |= 8;
        return x ^ flags;
    }

    public static int Alias(int x)
    {
        Parent[] entries = { new Child(), new Other() };
        ref Parent slot = ref entries[0];
        int flags = slot.Read() == 13 ? 1 : 0;
        Write(ref slot, entries[1]);
        if (ReferenceEquals(entries[0], entries[1]) && Observe(in slot) == 21) flags |= 2;
        entries[0] = new Parent();
        GC.Collect();
        if (slot.Read() == 7 && entries[1].Read() == 21) flags |= 4;
        slot = null;
        if (entries[0] == null) flags |= 8;
        return x ^ flags;
    }

    public static int Contract(int x)
    {
        IReader[] entries = new IReader[2];
        Assign(out entries[0], new Child());
        ref IReader slot = ref entries[0];
        int flags = Inspect(in slot) == 13 ? 1 : 0;
        Replace(ref slot, new Other());
        if (entries[0].Read() == 21 && slot is Other) flags |= 2;
        slot = new Explicit();
        if (entries[0].Read() == 31 && entries[1] == null) flags |= 4;
        slot = null;
        GC.Collect();
        if (entries[0] == null) flags |= 8;
        return x ^ flags;
    }

    public static int KeepAlive(int x)
    {
        ref Parent slot = ref (new Parent[] { new Child(), new Other() })[1];
        GC.Collect();
        int flags = Observe(in slot) == 21 ? 1 : 0;
        Write(ref slot, new Child());
        GC.Collect();
        if (slot.Read() == 13) flags |= 2;
        slot = new Other();
        GC.Collect();
        if (slot.Read() == 21) flags |= 4;
        slot = null;
        if (slot == null) flags |= 8;
        return x ^ flags;
    }

    public static int ReadOnly(int x)
    {
        Child[] items = { new Child() };
        Parent[] parent = items;
        IReader[] reader = items;
        int flags = Observe(in parent[0]) == 13 ? 1 : 0;
        if (Inspect(in reader[0]) == 13) flags |= 2;
        try { Write(ref parent[0], items[0]); }
        catch (ArrayTypeMismatchException) { flags |= 4; }
        try { Replace(ref reader[0], items[0]); }
        catch (ArrayTypeMismatchException) { flags |= 8; }
        return x ^ flags;
    }

    public static int Errors(int x)
    {
        Parent[] parent = null;
        int flags = 0;
        try { Write(ref parent[0], null); }
        catch (NullReferenceException) { flags |= 1; }
        parent = new Parent[1];
        int index = (x & 1) == 0 ? -1 : parent.Length;
        try { Write(ref parent[index], null); }
        catch (IndexOutOfRangeException) { flags |= 2; }
        parent = Array.Empty<Parent>();
        try { Write(ref parent[0], null); }
        catch (IndexOutOfRangeException) { flags |= 4; }
        parent = new Child[0];
        try { Write(ref parent[0], null); }
        catch (IndexOutOfRangeException) { flags |= 8; }
        catch (ArrayTypeMismatchException) { flags |= 16; }
        return x ^ flags;
    }

    public static int Erased(int x)
    {
        var child = new Child();
        object[] view = new Child[] { child };
        int flags = Same(in view[0], child) ? 1 : 0;
        try { ReplaceObject(ref view[0], child); }
        catch (ArrayTypeMismatchException) { flags |= 2; }
        object[] items = new object[2];
        ref object slot = ref items[1];
        ReplaceObject(ref slot, child);
        if (((IReader)items[1]).Read() == 13 && Same(in slot, child)) flags |= 4;
        slot = null;
        if (items[1] == null && ReferenceEquals(view[0], child)) flags |= 8;
        return x ^ flags;
    }

    public static int Join(int x)
    {
        Parent[] items = { new Child(), new Other() };
        Handle handle = new Handle { Current = new Parent() };
        bool first = (x & 1) == 0;
        ref Parent selected = ref (first ? ref items[0] : ref items[1]);
        int flags = selected.Read() == (first ? 13 : 21) ? 1 : 0;
        Write(ref selected, new Parent());
        if (items[first ? 0 : 1].Read() == 7 && items[first ? 1 : 0].Read() != 7) flags |= 2;
        ref Parent mixed = ref (first ? ref handle.Current : ref items[1]);
        GC.Collect();
        mixed = new Child();
        if (handle.Current.Read() == (first ? 13 : 7)) flags |= 4;
        if (items[1].Read() == (first ? 21 : 13)) flags |= 8;
        return x ^ flags;
    }
}

public static class Reference
{
    private static void Print(string method, Func<int, int> run)
    {
        Console.WriteLine($"ArrayBorrow.Cases\t{method}\t{run(0)}\t{run(1)}\t{run(-1)}\t{run(int.MinValue)}\t{run(int.MaxValue)}");
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Print(nameof(Cases.Dispatch), Cases.Dispatch);
        Print(nameof(Cases.Alias), Cases.Alias);
        Print(nameof(Cases.Contract), Cases.Contract);
        Print(nameof(Cases.KeepAlive), Cases.KeepAlive);
        Print(nameof(Cases.ReadOnly), Cases.ReadOnly);
        Print(nameof(Cases.Errors), Cases.Errors);
        Print(nameof(Cases.Erased), Cases.Erased);
        Print(nameof(Cases.Join), Cases.Join);
    }
}
