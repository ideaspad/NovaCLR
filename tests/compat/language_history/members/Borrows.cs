public static class ArrayViews
{
    extension(ref Meter meter)
    {
        public void operator -=(int amount) => meter.Level -= amount;
    }

    extension(Meter)
    {
        public static Meter operator *(Meter value, int factor)
        {
            value.Level *= factor;
            return value;
        }
    }

    extension<T>(T[] items)
    {
        public ref T FirstSlot => ref items[0];
        public ref readonly T LastView => ref items[items.Length - 1];
    }
}

public sealed class Cursor
{
    public int Reads;

    public ref Meter this[Meter[] items, int index]
    {
        get
        {
            Reads++;
            return ref items[index];
        }
    }

    public ref readonly Meter Observe(Meter[] items, int index) => ref items[index];
    public ref readonly int this[int[] items, int index] => ref items[index];
    public ref int Edit(int[] items, int index) => ref items[index];
}

public sealed class MeterRack
{
    public Meter[] Cells = new Meter[2];
    public int Reads;

    public ref Meter this[int index]
    {
        get
        {
            Reads++;
            return ref Cells[index];
        }
    }
}

internal struct LinkedCell
{
    public object Owner;
}

internal sealed class LinkedRack
{
    public LinkedCell[] Cells = new LinkedCell[1];
}

public sealed class MeterBox
{
    public Meter Value;
    public ref Meter this[int index] => ref Value;
}

internal sealed class LinkedBox
{
    public LinkedCell Value;
}

public static partial class Language14
{
    public static int GenericMeterBorrow()
    {
        var cells = new Meter[1];
        ref readonly Meter view = ref cells.LastView;
        cells.FirstSlot += 3;
        int before = view.Writes;
        cells.FirstSlot += 2;
        return 100 * before + 10 * view.Writes + cells[0].Level;
    }

    public static int GenericIntBorrow()
    {
        var cells = new int[1];
        ref readonly int view = ref cells.LastView;
        cells.FirstSlot += 9;
        int before = view;
        cells.FirstSlot += 4;
        return 100 * before + view;
    }

    public static int IndexedAssignment()
    {
        var cells = new Meter[2];
        var cursor = new Cursor();
        int key = 0;
        ref readonly Meter view = ref cursor.Observe(cells, 0);
        cursor[cells, key++] += 5;
        cursor[cells, key++].Shift(2);
        return 10000 * cursor.Reads + 1000 * key + 100 * view.Writes
            + 10 * cells[0].Level + cells[1].Level;
    }

    public static int ReadOnlyIndex()
    {
        var cells = new int[1];
        var cursor = new Cursor();
        ref readonly int view = ref cursor[cells, 0];
        cursor.Edit(cells, 0) += 19;
        return view;
    }

    public static int ExtensionAssignment()
    {
        var rack = new MeterRack();
        ref readonly Meter view = ref rack.Cells.LastView;
        rack[1] += 5;
        rack[1] -= 2;
        rack.Cells.FirstSlot -= 3;
        rack[1] *= 2;
        return 1000 * rack.Reads + 100 * view.Writes + 10 * rack.Cells[1].Level + rack.Cells[0].Level;
    }

    public static int RackReplacement()
    {
        var rack = new MeterRack();
        ref Meter previous = ref rack[0];
        previous += 5;
        ref readonly Meter observed = ref rack.Cells.LastView;
        rack[1] += 2;
        rack.Cells = new Meter[1];
        rack[0] += 9;
        return 1000 * rack.Reads + 100 * previous.Level + 10 * observed.Writes + rack.Cells[0].Level;
    }

    public static int RackRecovery()
    {
        var rack = new MeterRack();
        int rhs = 0;
        try { rack[2] += ++rhs; }
        catch (System.IndexOutOfRangeException)
        {
            rack[1] += ++rhs;
            return 100 * rack.Reads + 10 * rhs + rack.Cells[1].Level;
        }
        return -1;
    }

    public static int EmbeddedUpdate()
    {
        var box = new MeterBox();
        ref Meter slot = ref box[0];
        box[1] += 2;
        Meter snapshot = box.Value;
        box.Value = new Meter(5);
        slot += 3;
        return 1000 * Encode(snapshot) + Encode(box.Value);
    }

    private static ref readonly int ViewAt(int index, int[] cells) => ref cells[index];

    public static int ForwardedView()
    {
        var cells = new int[1];
        ref readonly int view = ref ViewAt(0, cells);
        cells[0] = 41;
        return view;
    }

    // Private guard cases are exercised only by the C ABI verifier.
    private static MeterRack saved;

    private static int PersistentRack()
    {
        saved = new MeterRack();
        return saved.Cells.Length;
    }

    private static int ReferenceRack()
    {
        var rack = new LinkedRack();
        rack.Cells[0].Owner = rack;
        return rack.Cells.Length;
    }

    private static int CollectedRack()
    {
        var rack = new MeterRack();
        System.GC.Collect();
        return rack.Cells.Length;
    }

    private static int ReferenceBox()
    {
        var box = new LinkedBox();
        box.Value.Owner = box;
        return 1;
    }
}
