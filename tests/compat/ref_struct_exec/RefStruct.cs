using System.Runtime.InteropServices;
using System.Runtime.CompilerServices;
using System;

public sealed class Cell
{
    public int Amount;
}

[StructLayout(LayoutKind.Sequential)]
public struct Entry
{
    public int Code;
    public string Name;
    public int[] Items;
    public Cell Owner;
}

[StructLayout(LayoutKind.Sequential)]
public struct Shelf
{
    public Entry First;
    public int Label;
    public Entry Second;
}

// Deliberately layout-compatible, but not a valid unbox target for Entry.
[StructLayout(LayoutKind.Sequential)]
public struct Other
{
    public int Code;
    public string Name;
    public int[] Items;
    public Cell Owner;
}

[StructLayout(LayoutKind.Sequential)]
public struct Cabinet
{
    public int Number;
    public Shelf Row;
}

[StructLayout(LayoutKind.Sequential)]
public struct Parcel
{
    public object Payload;
    public object Backup;
}

public static class RefCases
{
    private static Entry Make(int x, int y)
    {
        Entry result = default;
        result.Code = x ^ y;
        result.Name = x < y ? "incoming" : "out";
        result.Items = new int[2];
        result.Items[0] = x;
        result.Items[1] = y;
        result.Owner = new Cell();
        result.Owner.Amount = x * 3 - y;
        return result;
    }

    private static int Score(Entry value) =>
        value.Code + 7 * value.Name.Length + 11 * value.Items[0] +
        17 * value.Items[1] + 23 * value.Owner.Amount;

    private static int Empty(Entry value)
    {
        int flags = value.Code;
        if (value.Name is null) flags += 1;
        if (value.Items is null) flags += 2;
        if (value.Owner is null) flags += 4;
        return flags;
    }

    private static Entry Replace(Entry copy, int amount)
    {
        copy.Code = copy.Code + amount;
        copy.Name = "replacement";
        copy.Items = new int[2];
        copy.Items[1] = amount;
        copy.Owner = new Cell();
        copy.Owner.Amount = amount - 5;
        return copy;
    }

    private static void Move(ref Entry source, ref Entry destination)
    {
        destination = source;
        source = default;
    }

    private static Entry Unpack(object value) => (Entry)value;

    public static int Construct(int x, int y) => Score(Make(x, y));

    public static int Clear(int x, int y)
    {
        Entry source = Make(x, y);
        Entry snapshot = source;
        source = default;
        return Empty(source) * 29 + Score(snapshot);
    }

    public static int Local(int x, int y)
    {
        Entry source = Make(x, y);
        Entry copy = source;
        copy.Name = "local";
        copy.Code = y;
        copy.Items = new int[2];
        copy.Items[0] = 19;
        copy.Owner = new Cell();
        copy.Owner.Amount = x;
        return Score(source) * 31 + Score(copy);
    }

    public static int Shared(int x, int y)
    {
        Entry source = Make(x, y);
        Entry copy = source;
        copy.Items[1] = x + 3;
        source.Owner.Amount = y - 4;
        int flags = copy.Items == source.Items ? 1 : 0;
        if (copy.Owner == source.Owner) flags += 2;
        return 5 * flags + source.Items[1] * 17 + copy.Owner.Amount * 31;
    }

    public static int Passed(int x, int y)
    {
        Entry source = Make(x, y);
        Entry returned = Replace(source, x + y);
        return Score(source) * 37 + Score(returned);
    }

    public static int Transfer(int x, int y)
    {
        Entry source = Make(x, y);
        Entry target = Make(y, x);
        Move(ref source, ref target);
        return Empty(source) + 41 * Score(target);
    }

    public static int Boxed(int x, int y)
    {
        Entry source = Make(x, y);
        object box = source;
        source.Name = "changed";
        source.Code = source.Code + 47;
        Entry first = Unpack(box);
        first.Items[0] = 3 - y;
        first.Owner.Amount = x + 7;
        first.Name = "a";
        first.Owner = new Cell();
        Entry second = Unpack(box);
        return Score(source) * 3 + Score(first) * 5 + Score(second) * 7;
    }

    public static int Nested(int x, int y)
    {
        Shelf source = default;
        source.Label = x;
        source.First = Make(x, y);
        source.Second = source.First;
        Shelf copy = source;
        copy.First.Items[0] = y - x;
        copy.First.Owner.Amount = x - 5;
        copy.Second = Replace(copy.Second, 19);
        source.Second.Name = "nested";
        copy.Label = y;
        return source.Label + 3 * copy.Label + 5 * Score(source.First) +
               7 * Score(source.Second) + 11 * Score(copy.First) + 13 * Score(copy.Second);
    }

    public static int NestedMove(int x, int y)
    {
        Shelf shelf = default;
        shelf.First = Make(x, y);
        shelf.Second = Make(y, x);
        Move(ref shelf.First, ref shelf.Second);
        return Empty(shelf.First) + 53 * Score(shelf.Second);
    }

    public static int NestedBox(int x, int y)
    {
        Shelf source = default;
        source.First = Make(x, y);
        source.Second = Make(y, x);
        object box = source;
        source.First = default;
        source.Second.Items[1] = y + 3;
        Shelf copy = (Shelf)box;
        return Empty(source.First) + 59 * Score(copy.First) + 61 * Score(copy.Second);
    }

    public static int ReadAlias(int x, int y)
    {
        Shelf shelf = default;
        shelf.First = Make(x, y);
        ref string name = ref shelf.First.Name;
        shelf.First = Make(y, x);
        return name.Length + 3 * shelf.First.Name.Length;
    }

    public static int WriteAlias(int x, int y)
    {
        Shelf shelf = default;
        shelf.First = Make(x, y);
        Shelf copy = shelf;
        ref Cell owner = ref shelf.First.Owner;
        shelf.First = Make(y, x);
        owner = copy.First.Owner;
        copy.First.Owner.Amount += 7;
        return Score(shelf.First) + (shelf.First.Owner == copy.First.Owner ? 11 : 0);
    }

    public static int ClearAlias(int x, int y)
    {
        Entry value = Make(x, y);
        ref int[] items = ref value.Items;
        Entry copy = value;
        items = null;
        return Empty(value) + 13 * Score(copy);
    }

    private static int CopyShelf(Shelf input, Shelf[] items)
    {
        ref string name = ref input.First.Name;
        input = items[1];
        int seen = name.Length;
        input.First.Name = "copy";
        input.First.Items[0] += 7;
        input.First.Owner.Amount -= 5;
        return seen * 17 + Score(input.First);
    }

    public static int ArrayCopy(int x, int y)
    {
        Shelf[] items = new Shelf[2];
        items[0].First = Make(x, y);
        items[1].First = Make(y, x);
        int seen = CopyShelf(items[0], items);
        return seen + 3 * Score(items[0].First) + 7 * Score(items[1].First);
    }

    public static int ArrayReplace(int x, int y)
    {
        Shelf[] items = new Shelf[2];
        items[0].First = Make(x, y);
        items[1].First = Make(y, x);
        ref Cell cell = ref items[0].First.Owner;
        items[0] = items[1];
        cell = new Cell();
        items[0].First.Owner.Amount += x;
        return Score(items[0].First) + 37 * Score(items[1].First);
    }

    public static int ArraySelect(int x, int y)
    {
        Shelf[] items = new Shelf[1];
        items[0].First = Make(x, y);
        Other spare = default;
        spare.Owner = new Cell();
        ref Cell cell = ref (x < y ? ref items[0].First.Owner : ref spare.Owner);
        cell = Make(y, x).Owner;
        return items[0].First.Owner.Amount * 5 + spare.Owner.Amount;
    }

    private static Cabinet Fill(int x, int y)
    {
        Cabinet result = default;
        result.Number = x;
        result.Row.Label = y;
        result.Row.First = Make(x, y);
        result.Row.Second = Make(y, x);
        return result;
    }

    public static int DeepArrayCopy(int x, int y)
    {
        Cabinet[] items = new Cabinet[2];
        items[0] = Fill(x, y);
        items[1] = items[0];
        System.GC.Collect();
        items[1].Row.First.Items[0] = y + 5;
        items[0].Row.Second.Owner.Amount = x - 7;
        items[1].Row.First.Name = "new name";
        items[1].Row.Second.Code = y - x;
        items[1].Row.Label = x;
        items[1].Number = y;
        System.GC.Collect();
        return items[0].Number + 3 * items[1].Number +
               5 * items[0].Row.Label + 7 * items[1].Row.Label +
               11 * Score(items[0].Row.First) + 13 * Score(items[1].Row.First) +
               17 * Score(items[0].Row.Second) + 19 * Score(items[1].Row.Second);
    }

    public static int DeepBoxCopy(int x, int y)
    {
        object box = Fill(x, y);
        System.GC.Collect();
        Cabinet copy = (Cabinet)box;
        copy.Row.First.Owner.Amount = x + y;
        copy.Row.Second.Items[1] = x - y;
        copy.Row.Second.Owner = new Cell();
        copy.Row.Second.Owner.Amount = x + 13;
        copy.Row.First = default;
        System.GC.Collect();
        Cabinet original = (Cabinet)box;
        return Empty(copy.Row.First) + 23 * Score(copy.Row.Second) +
               29 * Score(original.Row.First) + 31 * Score(original.Row.Second);
    }

    private static Cabinet UpdateCabinet(Cabinet copy, ref Entry live)
    {
        copy.Row.First.Items[1] += copy.Number;
        copy.Row.First.Owner.Amount -= copy.Row.Label;
        copy.Row.First.Name = "copy";
        copy.Row.Label = copy.Row.Label ^ copy.Number;
        live = Replace(live, copy.Row.Label);
        System.GC.Collect();
        copy.Row.Second.Owner.Amount += 13;
        return copy;
    }

    public static int PassArrayElement(int x, int y)
    {
        Cabinet[] items = new Cabinet[2];
        items[0] = Fill(x, y);
        items[1] = UpdateCabinet(items[0], ref items[0].Row.Second);
        System.GC.Collect();
        return items[0].Row.Label + 3 * items[1].Row.Label +
               5 * Score(items[0].Row.First) + 7 * Score(items[1].Row.First) +
               11 * Score(items[0].Row.Second) + 13 * Score(items[1].Row.Second);
    }

    private static Cabinet Overwrite(ref Cabinet item)
    {
        item = Fill(item.Row.Label + 7, item.Number - 11);
        System.GC.Collect();
        return item;
    }

    private static Cabinet Merge(Cabinet before, Cabinet after)
    {
        before.Row.Second = after.Row.First;
        before.Row.Second.Owner.Amount += 17;
        before.Row.First.Items[0] = after.Number;
        return before;
    }

    public static int CaptureArrayElement(int x, int y)
    {
        Cabinet[] items = new Cabinet[2];
        items[0] = Fill(x, y);
        // The first argument must survive replacement of its source by the second.
        items[1] = Merge(items[0], Overwrite(ref items[0]));
        return items[0].Number + 19 * items[1].Number +
               23 * Score(items[0].Row.First) + 29 * Score(items[0].Row.Second) +
               31 * Score(items[1].Row.First) + 37 * Score(items[1].Row.Second);
    }

    private static Cabinet Take(ref Cabinet source)
    {
        Cabinet result = source;
        source = default;
        System.GC.Collect();
        return result;
    }

    public static int ReturnCopies(int x, int y)
    {
        Cabinet source = Fill(x, y);
        Cabinet original = Take(ref source);
        Cabinet left = original;
        Cabinet right = original;
        System.GC.Collect();
        left.Row.First.Owner = new Cell();
        left.Row.First.Owner.Amount = x + 17;
        left.Row.Second.Items[0] = y - 11;
        left.Row.Label = x ^ 7;
        right.Row.Second.Items = new int[2];
        right.Row.Second.Items[1] = y + 19;
        right.Row.First.Owner.Amount = x - 23;
        right.Number = y ^ 13;
        System.GC.Collect();
        int flags = original.Row.First.Owner == right.Row.First.Owner ? 1 : 0;
        if (original.Row.First.Owner != left.Row.First.Owner) flags += 2;
        if (original.Row.Second.Items == left.Row.Second.Items) flags += 4;
        if (original.Row.Second.Items != right.Row.Second.Items) flags += 8;
        return flags + 17 * Empty(source.Row.First) + 19 * Empty(source.Row.Second) +
               23 * original.Number + 29 * original.Row.Label + 31 * left.Number +
               37 * left.Row.Label + 41 * right.Number + 43 * right.Row.Label +
               47 * Score(original.Row.First) + 53 * Score(original.Row.Second) +
               59 * Score(left.Row.First) + 61 * Score(left.Row.Second) +
               67 * Score(right.Row.First) + 71 * Score(right.Row.Second);
    }

    public static int ReturnOwner(int x, int y)
    {
        Cabinet source = Fill(x, y);
        Cabinet original = Take(ref source);
        Cabinet copy = original;
        copy.Row.Second.Owner = null;
        System.GC.Collect();
        Cabinet selected = x == 0 ? copy : original;
        return selected.Row.Second.Owner.Amount;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Parcel Pack(int x, int y, WeakReference<int[]> witness)
    {
        Cabinet cabinet = Fill(x, y);
        witness.SetTarget(cabinet.Row.Second.Items);
        Parcel inner = default;
        inner.Payload = cabinet;
        Parcel outer = default;
        outer.Payload = inner;
        outer.Backup = outer.Payload;
        return outer;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Sample(Parcel parcel, WeakReference<int[]> witness)
    {
        GC.Collect();
        if (!witness.TryGetTarget(out int[] cells)) return -101;
        Parcel inner = (Parcel)parcel.Payload;
        Cabinet cabinet = (Cabinet)inner.Payload;
        if (cells != cabinet.Row.Second.Items || parcel.Payload != parcel.Backup) return -103;
        cells[1] = unchecked(cells[1] + 37);
        return unchecked(Score(cabinet.Row.First) + 3 * Score(cabinet.Row.Second)) & int.MaxValue;
    }

    // Keep the JIT's outgoing value-type argument spill out of the weak-only frame.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Visit(int x, int y, WeakReference<int[]> witness) =>
        Sample(Pack(x, y, witness), witness);

    public static int NestedBoxLifetime(int x, int y)
    {
        var witness = new WeakReference<int[]>(new int[0]);
        int score = Visit(x, y, witness);
        GC.Collect();
        return witness.TryGetTarget(out _) ? -107 : score;
    }

    public static int NestedBoxCast(int x, int y)
    {
        Parcel parcel = default;
        parcel.Backup = new Other();
        ref object payload = ref parcel.Payload;
        payload = Make(x, y);
        GC.Collect();
        object selected = payload;
        if (x == 0) selected = parcel.Backup;
        return Score((Entry)selected);
    }

    public static int BranchBoxCast(int x, int y)
    {
        Parcel parcel = default;
        ref object payload = ref parcel.Payload;
        if (x == 0) payload = new Other();
        else payload = Make(x, y);
        GC.Collect();
        return Score((Entry)payload);
    }

    public static int BranchBoxJoin(int x, int y)
    {
        Parcel left = default;
        Parcel right = default;
        left.Payload = Make(x, y);
        right.Backup = Make(y, x);
        ref object selected = ref left.Payload;
        if (x < y) selected = ref right.Backup;
        GC.Collect();
        Entry before = (Entry)selected;
        before.Owner.Amount += 17;
        selected = Make(x + 3, y - 7);
        GC.Collect();
        int flags = selected == left.Payload ? 1 : 0;
        if (selected == right.Backup) flags += 2;
        return flags + 3 * Score(before) + 5 * Score((Entry)left.Payload) + 7 * Score((Entry)right.Backup);
    }

    private static int ExchangeBox(ref object target, int x, int y)
    {
        GC.Collect();
        Entry before = (Entry)target;
        before.Items[0] = unchecked(x - y);
        target = Make(unchecked(x + 13), unchecked(y - 17));
        GC.Collect();
        return unchecked(Score(before) * 3 + Score((Entry)target));
    }

    private static int ForwardBox(ref object first, ref object second, int x, int y)
    {
        ref object selected = ref first;
        if (x < y) selected = ref second;
        return ExchangeBox(ref selected, x, y);
    }

    public static int RelayBox(int x, int y)
    {
        Parcel pair = default;
        pair.Payload = Make(x, y);
        pair.Backup = Make(y, x);
        Parcel saved = pair;
        int seen = ForwardBox(ref pair.Payload, ref pair.Backup, x, y);
        int flags = pair.Payload == saved.Payload ? 1 : 0;
        if (pair.Backup == saved.Backup) flags += 2;
        return unchecked(flags + 5 * seen + 7 * Score((Entry)pair.Payload) + 11 * Score((Entry)pair.Backup) +
                         13 * Score((Entry)saved.Payload) + 17 * Score((Entry)saved.Backup));
    }

    private static int ReadBox(ref object target)
    {
        GC.Collect();
        return Score((Entry)target);
    }

    private static int PassBox(ref object target) => ReadBox(ref target);

    public static int RelayBoxCast(int x, int y)
    {
        Parcel pair = default;
        if (x == 0) pair.Payload = new Other();
        else if (x != -1) pair.Payload = Make(x, y);
        return PassBox(ref pair.Payload);
    }

    private static void StoreBox(out object target, int x, int y)
    {
        target = Make(x, y);
        GC.Collect();
    }

    private static int ObserveBox(in object target)
    {
        GC.Collect();
        return Score((Entry)target);
    }

    private static int SetAndObserve(out object destination, in object view, int x, int y)
    {
        StoreBox(out destination, x, y);
        return unchecked(3 * ObserveBox(in view) + 5 * ObserveBox(in destination));
    }

    public static int DirectedBox(int x, int y)
    {
        Parcel pair = default;
        pair.Payload = Make(y, x);
        pair.Backup = Make(~x, ~y);
        ref object view = ref (x <= y ? ref pair.Payload : ref pair.Backup);
        int seen = SetAndObserve(out pair.Payload, in view, x, y);
        return unchecked(seen + 7 * Score((Entry)pair.Payload) + 11 * Score((Entry)pair.Backup));
    }

    private static ref object BorrowBox(ref object value) => ref value;

    private static ref object PickBox(ref object left, ref object right, int mode) =>
        ref (mode < 0 ? ref left : ref right);

    private static ref object FieldBox(ref Parcel pair, int mode) =>
        ref PickBox(ref pair.Payload, ref pair.Backup, mode);

    private static ref object ThroughCopy(ref object value, Parcel copy, in object observer, in Parcel snapshot)
    {
        copy.Payload = observer;
        copy.Backup = snapshot.Payload;
        GC.Collect();
        return ref BorrowBox(ref value);
    }

    public static int ReturnedAlias(int x, int y)
    {
        Parcel pair = default;
        pair.Payload = Make(x, y);
        pair.Backup = Make(y, x);
        Parcel original = pair;
        Entry before = (Entry)FieldBox(ref pair, x);
        before.Items[0] = unchecked(y + 17);
        ThroughCopy(ref FieldBox(ref pair, x), pair, in pair.Backup, in original) = Make(~x, ~y);
        GC.Collect();
        int flags = pair.Payload == original.Payload ? 1 : 0;
        if (pair.Backup == original.Backup) flags += 2;
        return unchecked(flags + 3 * Score(before) + 5 * Score((Entry)pair.Payload) +
                         7 * Score((Entry)pair.Backup) + 11 * Score((Entry)original.Payload) +
                         13 * Score((Entry)original.Backup));
    }

    public static int ReturnedCast(int x, int y)
    {
        Parcel pair = default;
        if (x != 0) pair.Payload = Make(x, y);
        if (x < 0) pair.Payload = new Other();
        return Score((Entry)BorrowBox(ref pair.Payload));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ref object NewOwner(int x, int y, WeakReference<int[]> witness)
    {
        Parcel[] owner = new Parcel[1];
        owner[0].Payload = new Cell { Amount = x };
        Entry neighbor = Make(y, x);
        witness.SetTarget(neighbor.Items);
        owner[0].Backup = neighbor;
        return ref BorrowBox(ref owner[0].Payload);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int HoldReturned(int x, int y, WeakReference<int[]> witness)
    {
        // The returned interior address is the only strong root of the array.
        ref object location = ref NewOwner(x, y, witness);
        GC.Collect();
        if (!witness.TryGetTarget(out var items)) return -111;
        Cell before = (Cell)location;
        location = new Cell { Amount = unchecked(y + 19) };
        return unchecked(before.Amount + 3 * ((Cell)location).Amount + 5 * items[0] + 7 * items[1]) & int.MaxValue;
    }

    public static int ReturnedOwner(int x, int y)
    {
        var witness = new WeakReference<int[]>(new int[0]);
        int score = HoldReturned(x, y, witness);
        GC.Collect();
        return witness.TryGetTarget(out _) ? -113 : score;
    }

    public static int ReadOwner(int x, int y)
    {
        Entry value = Make(x, y);
        if (x == 0) value.Owner = null;
        return value.Owner.Amount;
    }

    public static int WrongBox(int x, int y)
    {
        if (x == 0) return Unpack(null).Code;
        if (x < 0) return Unpack(new Other()).Code;
        return Unpack(Make(x, y)).Code;
    }
}
