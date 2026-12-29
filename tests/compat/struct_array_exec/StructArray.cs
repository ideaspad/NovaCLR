using System.Runtime.InteropServices;

public sealed class Owner
{
    public int Code;
}

[StructLayout(LayoutKind.Sequential)]
public struct Payload
{
    public int Tag;
    public long Stamp;
    public string Name;
    public int[] Values;
    public Owner Owner;
}

[StructLayout(LayoutKind.Sequential)]
public struct Parcel
{
    public int Tag;
    public Payload Item;
}

public static class ArrayCases
{
    private static Payload Make(int x, int y)
    {
        Payload value = default;
        value.Tag = x ^ y;
        value.Stamp = ((long)x << 32) | (uint)y;
        value.Name = x < y ? "north" : "southwest";
        value.Values = new int[2];
        value.Values[0] = x;
        value.Values[1] = y;
        value.Owner = new Owner();
        value.Owner.Code = x * 7 - y;
        return value;
    }

    private static int Score(Payload value) =>
        value.Tag + 3 * (int)value.Stamp + 5 * (int)(value.Stamp >> 32) + 7 * value.Name.Length
        + 11 * value.Values[0] + 13 * value.Values[1] + 17 * value.Owner.Code;

    private static int Empty(Payload value)
    {
        int flags = value.Tag;
        if (value.Stamp == 0) flags += 1;
        if (value.Name == null) flags += 2;
        if (value.Values == null) flags += 4;
        if (value.Owner == null) flags += 8;
        return flags;
    }

    private static Payload[] Pair(int x, int y)
    {
        var values = new Payload[3];
        values[0] = Make(x, y);
        values[1] = Make(y, ~x);
        return values;
    }

    private static Payload GetAt(Payload[] values, int index) => values[index];

    private static void PutAt(Payload[] values, int index, Payload item) => values[index] = item;

    private static void ReplaceAt(ref Payload item, int x, int y)
    {
        item = Make(x, y);
        item.Tag = ~item.Tag;
    }

    private static void Overwrite(Payload[] values, ref Payload held, int x, int y)
    {
        values[0] = Make(x, y);
        held.Tag = held.Tag ^ 0x13579b;
        held.Stamp = ~held.Stamp;
        held.Owner.Code = ~held.Owner.Code;
    }

    public static int Zero(int x, int y)
    {
        Payload[] values = Pair(x, y);
        int before = Empty(values[2]);
        values[2] = values[1];
        values[1] = default;
        return before + 19 * Empty(values[1]) + 23 * Score(values[2]);
    }

    public static int Copy(int x, int y)
    {
        Payload[] values = Pair(x, y);
        values[2] = values[0];
        values[2].Name = "new";
        values[2].Tag = y;
        values[2].Values = new int[2];
        values[2].Values[1] = 53;
        values[2].Owner = new Owner();
        values[2].Owner.Code = x;
        return Score(values[0]) + 23 * Score(values[1]) + 29 * Score(values[2]);
    }

    public static int Shared(int x, int y)
    {
        Payload[] values = Pair(x, y);
        Payload snapshot = values[0];
        values[1] = snapshot;
        snapshot.Tag = y;
        snapshot.Values[1] = x + 3;
        values[1].Owner.Code = y - 7;
        return Score(values[0]) + 29 * Score(snapshot) + 31 * Score(values[1]);
    }

    public static int Replace(int x, int y)
    {
        Payload[] values = Pair(x, y);
        Payload before = values[1];
        ReplaceAt(ref values[1], x, y);
        return Score(before) + 37 * Score(values[1]);
    }

    public static int Pass(int x, int y)
    {
        Payload[] a = Pair(x, y);
        Payload[] b = Pair(y, x);
        Payload copy = GetAt(a, 1);
        PutAt(b, 0, copy);
        copy.Name = "other";
        a[1].Tag = 13;
        b[0].Values[0] = 41;
        return Score(copy) + 43 * Score(GetAt(a, 1)) + 47 * Score(GetAt(b, 0));
    }

    public static int Rebind(int x, int y)
    {
        Payload[] values = Pair(x, y);
        Payload old = values[0];
        Overwrite(values, ref values[0], y, ~x);
        return Score(old) + 53 * Score(values[0]);
    }

    public static int Nested(int x, int y)
    {
        var items = new Parcel[2];
        items[0].Tag = x;
        items[0].Item = Make(x, y);
        items[1] = items[0];
        items[0].Item.Values[1] = x + 3;
        items[1].Item.Name = "nested";
        items[1].Tag = y;
        Parcel copy = items[1];
        ReplaceAt(ref items[1].Item, x, ~y);
        return items[0].Tag + 3 * copy.Tag + Score(items[0].Item)
            + 59 * Score(copy.Item) + 61 * Score(items[1].Item);
    }

    private static void ReplaceParcel(Parcel[] items, ref Payload held, Parcel next)
    {
        items[0] = next;
        held.Name = "held";
        held.Tag = held.Tag + 67;
    }

    public static int NestedAlias(int x, int y)
    {
        var items = new Parcel[1];
        items[0].Item = Make(x, y);
        Parcel next = default;
        next.Tag = x;
        next.Item = Make(y, x);
        ReplaceParcel(items, ref items[0].Item, next);
        return items[0].Tag + Score(items[0].Item) + 71 * Score(next.Item);
    }

    public static int Boxed(int x, int y)
    {
        Payload[] values = Pair(x, y);
        object boxed = values[0];
        values[0].Tag = y;
        values[0].Stamp = 731L;
        Payload copy = (Payload)boxed;
        copy.Owner.Code = y + 19;
        copy.Name = "box";
        values[1] = (Payload)boxed;
        values[1].Values[0] = x - 3;
        return Score(values[0]) + 73 * Score(copy) + 79 * Score(values[1]);
    }

    public static int Length(int x, int y)
    {
        int count = x < 0 ? -1 : x & 3;
        var values = new Payload[count];
        return values.Length + y;
    }

    public static int ReadAt(int x, int y)
    {
        Payload[] values = y == 0 ? null : Pair(x, y);
        return GetAt(values, x).Tag;
    }

    public static int WriteAt(int x, int y)
    {
        Payload[] values = y == 0 ? null : Pair(x, y);
        PutAt(values, x, Make(y, x));
        return Score(values[x]);
    }

    // A null or invalid receiver must fail before Ignore starts.
    private static int Ignore(ref Payload item, int marker) => marker;
    public static int AddressAt(int x, int y)
    {
        Payload[] values = y == 0 ? null : Pair(x, y);
        return Ignore(ref values[x], y);
    }

    public static int NullLength(int x, int y)
    {
        Payload[] values = y == 0 ? null : Pair(x, y);
        return values.Length + x;
    }

    private static Parcel[] Parcels(int x, int y)
    {
        var items = new Parcel[2];
        items[0].Tag = x;
        items[0].Item = Make(x, y);
        return items;
    }

    private static Parcel TakeAndClear(Parcel[] items)
    {
        Parcel snapshot = items[0];
        items[0] = default;
        return snapshot;
    }

    private static void Restore(Parcel[] items, Parcel snapshot) => items[0] = snapshot;

    public static int RoundTrip(int x, int y)
    {
        Parcel[] items = Parcels(x, y);
        ref Payload held = ref items[0].Item;
        Parcel snapshot = TakeAndClear(items);
        int empty = Empty(held) + 19 * Empty(items[1].Item) + 23 * items[0].Tag;
        int before = Score(snapshot.Item);
        Restore(items, snapshot);
        int restored = Score(held);
        held.Tag = ~held.Tag;
        held.Owner.Code = x + 7;
        snapshot.Item.Values[0] = y;
        return empty + 29 * before + 31 * restored + 37 * Score(items[0].Item)
            + 41 * Score(snapshot.Item) + 43 * items[0].Tag;
    }

    private static void Exchange(ref Parcel left, ref Parcel right)
    {
        Parcel temp = left;
        left = right;
        right = temp;
    }

    public static int ExchangeAliases(int x, int y)
    {
        Parcel[] items = Parcels(x, y);
        items[1].Tag = y;
        items[1].Item = Make(~y, x);
        ref Payload held = ref items[0].Item;
        Exchange(ref items[0], ref items[x & 1]);
        held.Name = "slot-zero";
        held.Values[0] = y - 17;
        return 47 * items[0].Tag + 53 * items[1].Tag
            + 59 * Score(items[0].Item) + 61 * Score(items[1].Item);
    }

    public static int Retarget(int x, int y)
    {
        Parcel[] items = Parcels(x, y);
        ref Payload held = ref items[0].Item;
        items = Parcels(~y, x);
        held.Tag = held.Tag ^ 0x5347;
        int original = Score(held);
        int replacement = Score(items[0].Item);
        held = ref items[0].Item;
        ReplaceAt(ref held, y, x);
        return original + 67 * replacement + 71 * Score(items[0].Item);
    }

    private static int AllocateBetween(int x, int y)
    {
        int sum = 0;
        for (int i = 0; i < 24; i++)
        {
            // Successive empty arrays must not take ownership of a live element.
            var next = new Parcel[i % 3 == 2 ? 1 : 0];
            if (next.Length != 0)
            {
                next[0].Item = Make(x + i, y - i);
                sum += Score(next[0].Item);
            }
        }
        return sum;
    }

    public static int HeldAcrossAllocations(int x, int y)
    {
        Parcel[] items = Parcels(x, y);
        ref Payload held = ref items[0].Item;
        Parcel snapshot = items[0];
        int sum = AllocateBetween(x, y);
        held.Stamp = ~held.Stamp;
        held.Owner.Code = y - 73;
        return sum + 79 * Score(items[0].Item) + 83 * Score(snapshot.Item);
    }

    private static int ChildAt(Parcel[] items, int index, int marker) =>
        Ignore(ref items[index].Item, marker);

    public static int NestedAddress(int x, int y)
    {
        Parcel[] items = y == 0 ? null : y < 0 ? new Parcel[0] : Parcels(x, y);
        return ChildAt(items, x, y);
    }

    private static int IgnoreCell(ref int unused, int marker) => marker;

    public static int MatrixAddress(int x, int y)
    {
        int[,] cells = y < 0 ? null : y == 3 ? new int[0, 2] : new int[2, 2];
        return IgnoreCell(ref cells[x, y], x ^ y);
    }

    private static void MutateCells(ref int first, ref int second, int value)
    {
        first += value;
        System.GC.Collect();
        second ^= first + 11;
    }

    public static int MatrixAliases(int x, int y)
    {
        var cells = new int[2, 3, 2];
        cells[0, 2, 1] = x;
        cells[1, 0, 0] = y;
        ref int held = ref cells[0, 2, 1];
        if ((x & 1) == 0)
            MutateCells(ref held, ref cells[0, 2, 1], y);
        else
            MutateCells(ref held, ref cells[1, 0, 0], y);
        return cells[0, 2, 1] * 17 + cells[1, 0, 0];
    }

    public static int MatrixLowerBounds(int x, int y)
    {
        var array = System.Array.CreateInstance(typeof(int), new[] { 2, 3 }, new[] { -2, 7 });
        var cells = (int[,])array;
        ref int held = ref cells[-1, 7];
        cells[-1, 7] = x;
        cells[-2, 9] = y;
        MutateCells(ref held, ref cells[-2, 9], x);
        return cells[-2, 9] * 31 + (int)array.GetValue(-1, 7);
    }

    // verify.py replaces this rank-four TypeSpec with a matrix TypeSpec.
    // The four Int32 arguments then describe lower bound and length pairs.
    private static int[,] Bounded(int first, int rows, int second, int columns) =>
        (int[,])(System.Array)new int[first, rows, second, columns];

    public static int ExplicitOrigins(int x, int y)
    {
        var cells = Bounded(x, 2, y, 3);
        cells[x, y] = x ^ y;
        ref int last = ref cells[x + 1, y + 2];
        last = x + 17;
        return unchecked(cells[x, y] + 31 * cells[x + 1, y + 2] +
            37 * cells.GetLowerBound(0) + 41 * cells.GetUpperBound(1) +
            43 * cells.GetLength(0) + 47 * (int)cells.GetLongLength(1) +
            53 * cells.Rank + 59 * cells.Length);
    }

    public static int OriginLengths(int x, int y)
    {
        int rows = x < 0 ? -1 : x & 3;
        int columns = y < 0 ? -1 : y & 3;
        var cells = Bounded(int.MinValue, rows, -5, columns);
        return unchecked(cells.GetUpperBound(0) ^ cells.GetUpperBound(1) ^
            (cells.GetLength(0) * 17 + cells.GetLength(1) * 19 + (int)cells.LongLength));
    }

    public static int OriginDimension(int x, int y)
    {
        var cells = Bounded(-5, 2, -3, 1);
        return unchecked(cells.GetLength(x) + y);
    }

    // As for Bounded, verify.py maps the length-only constructor to the
    // CLI constructor with three pairs of lower bounds and lengths.
    private static int[,,] BoundedCube(int a, int rows, int b, int columns, int c, int depth) =>
        (int[,,])(System.Array)new int[a, rows, b, columns, c, depth];

    public static int CubeOrigins(int x, int y)
    {
        var cells = BoundedCube(x, 2, -3, 3, y, 4);
        cells[x, -3, y] = x ^ y;
        cells[x, -1, y + 3] = x + 17;
        cells[x + 1, -3, y] = y - 9;
        MutateCells(ref cells[x, -1, y + 3], ref cells[x + 1, -3, y], x);
        return unchecked(cells[x, -3, y] + 31 * cells[x, -1, y + 3] +
            37 * (int)cells.GetValue(x + 1, -3, y) + 41 * cells.GetLowerBound(0) +
            43 * cells.GetUpperBound(2) + 47 * cells.GetLength(1) +
            53 * (int)cells.GetLongLength(2) + 59 * cells.Rank + 61 * cells.Length);
    }

    public static int CubeLengths(int x, int y)
    {
        int depth = y < 0 ? -1 : y & 3;
        var cells = BoundedCube(int.MaxValue - 1, 2, -5, 3, int.MinValue, depth);
        return unchecked(x ^ cells.GetUpperBound(2) ^ cells.GetUpperBound(0) ^
            (cells.GetLength(2) * 17 + cells.GetLowerBound(1) * 19 + (int)cells.LongLength));
    }

    public static int CubeRead(int x, int y)
    {
        var cells = BoundedCube(1, 3, -3, 2, 1, 3);
        cells[1, -3, 1] = x + 13 * y;
        return cells[x, -3, y];
    }

    public static int CubeWrite(int x, int y)
    {
        var cells = BoundedCube(1, 2, 1, 3, -2, 4);
        cells[x, y, -2] = x - 23 * y;
        return cells[x, y, -2];
    }

    public static int CubeAddress(int x, int y)
    {
        int[,,] cells = y < 0 ? null : BoundedCube(1, 2, -2, 2, 1, y == 0 ? 0 : 3);
        return IgnoreCell(ref cells[x, y == 2 ? 0 : -1, y], x ^ y);
    }

    private static System.Array Relay(System.Array cells)
    {
        System.GC.Collect();
        return cells;
    }

    private static System.Array Update(System.Array cells, ref int held, int value)
    {
        var alias = Relay(cells);
        held += value;
        return alias;
    }

    private static int[,] MatrixRelay(int[,] cells, int x)
    {
        ref int held = ref cells[-3, 5];
        var other = (int[,])Update(cells, ref held, x);
        other[-2, 7] = held + 13;
        return other;
    }

    public static int MatrixFrames(int x, int y)
    {
        var cells = Bounded(-3, 2, 5, 3);
        cells[-3, 5] = y;
        var other = MatrixRelay(cells, x);
        System.GC.Collect();
        other[-3, 5] ^= x;
        return cells[-3, 5] + 17 * cells[-2, 7] + other.GetLowerBound(0);
    }

    private static int[,,] CubeRelay(int[,,] cells, int x)
    {
        ref int held = ref cells[2, -4, 7];
        var other = (int[,,])Update(cells, ref held, x);
        other[3, -4, 7] = held + 31;
        return other;
    }

    public static int CubeFrames(int x, int y)
    {
        var cells = BoundedCube(2, 2, -4, 3, 7, 4);
        cells[2, -4, 7] = y;
        var other = CubeRelay(cells, x);
        System.GC.Collect();
        other[2, -4, 7] ^= y;
        return cells[2, -4, 7] + 41 * cells[3, -4, 7] + other.GetUpperBound(2);
    }

    public static int VectorFrames(int x, int y)
    {
        var v = (int[])Relay(new int[] { x, y });
        System.GC.Collect();
        return v[0] + 19 * v[1];
    }

    public static int RankFrames(int x, int y)
    {
        var cells = Bounded(-3, 2, 5, 3);
        cells[-2, 7] = x;
        var alias = Relay(cells);
        if (alias is int[,,] || alias is int[]) return 0;
        try { return ((int[,,])alias)[0, 0, 0]; }
        catch (System.InvalidCastException) { return ((int[,])Relay(alias))[-2, 7] + y; }
    }

    public static int NullFrames(int x, int y)
    {
        System.Array cells = y < 0 ? null : Bounded(-3, 2, 5, 3);
        try { return Relay(cells).Length + x; }
        catch (System.NullReferenceException) { return x ^ y; }
    }

    private static System.Array CloneMatrixCells(System.Array source) => Relay((int[,])source.Clone());

    private static System.Array CloneCubeCells(System.Array source) => Relay((int[,,])source.Clone());

    public static int CloneMatrix(int x, int y)
    {
        var source = Bounded(-3, 2, -7, 3);
        source[-3, -7] = x;
        source[-2, -5] = y;
        var copy = (int[,])CloneMatrixCells(source);
        System.GC.Collect();
        copy[-3, -7] += 5;
        source[-2, -5] ^= 17;
        return unchecked(source[-3, -7] + 7 * source[-2, -5] + 11 * copy[-3, -7] +
            13 * copy[-2, -5] + 19 * copy.GetLowerBound(0) + 23 * copy.GetUpperBound(1));
    }

    private static System.Array ClearCells(System.Array cells, int index, int count)
    {
        System.Array.Clear(cells, index, count);
        return Relay(cells);
    }

    public static int ClearMatrix(int x, int y)
    {
        var cells = Bounded(-2, 2, -7, 3);
        cells[-2, -7] = 1;
        cells[-2, -6] = 2;
        cells[-2, -5] = 4;
        cells[-1, -7] = 8;
        cells[-1, -6] = 16;
        cells[-1, -5] = 32;
        var result = (int[,])ClearCells(cells, x, y);
        return result[-2, -7] + result[-2, -6] + result[-2, -5] +
            cells[-1, -7] + cells[-1, -6] + cells[-1, -5];
    }

    public static int ClearClonedCube(int x, int y)
    {
        var source = BoundedCube(-5, 2, -3, 2, -7, 2);
        source[-5, -2, -7] = x;
        source[-5, -2, -6] = 17;
        source[-4, -3, -7] = 29;
        source[-4, -3, -6] = y;
        var copy = (int[,,])CloneCubeCells(source);
        ref int held = ref copy[-5, -2, -6];
        var result = (int[,,])ClearCells(copy, -2, 2);
        System.GC.Collect();
        int score = unchecked(result[-5, -2, -7] + 3 * held + 7 * copy[-4, -3, -7] +
            11 * result[-4, -3, -6] + 13 * source[-5, -2, -6] + 17 * source[-4, -3, -7]);
        System.Array.Clear(result);
        return unchecked(score + 19 * copy[-5, -2, -7] + 23 * copy[-4, -3, -6] +
            29 * source[-5, -2, -7] + 31 * source[-4, -3, -6] + result.GetUpperBound(2));
    }

    private static int SameCells(System.Array left, System.Array right) =>
        object.ReferenceEquals(left, right) ? 1 : 0;

    public static int MatrixIdentity(int x, int y)
    {
        var source = Bounded(-7, 2, -3, 3);
        source[-6, -1] = x;
        var alias = Relay(source);
        var copy = CloneMatrixCells(source);
        var other = Relay(copy);
        System.GC.Collect();
        if (source == source.Clone() || alias == copy || SameCells(source, copy) != 0) return -1;
        if (source != alias || copy != other || SameCells(source, alias) != 1) return -2;
        ((int[,])other)[-6, -1] = y;
        return unchecked(37 * source[-6, -1] + ((int[,])copy)[-6, -1]);
    }

    public static int MatrixSyncRoot(int x, int y)
    {
        var source = BoundedCube(-1, 2, -2, 0, -3, 4);
        var copy = CloneCubeCells(source);
        if (source.SyncRoot != source || source.SyncRoot == copy.SyncRoot) return -1;
        if (copy.SyncRoot != Relay(copy) || Relay(source).SyncRoot != source.SyncRoot) return -2;
        return unchecked(x + 37 * y);
    }

    public static int EmptyCubeClone(int x, int y)
    {
        var source = BoundedCube(int.MinValue, 2, -9, 0, -3, 4);
        var copy = CloneCubeCells(source);
        var alias = ClearCells(copy, int.MinValue, 0);
        System.Array.Clear(source);
        System.GC.Collect();
        if (SameCells(source, copy) != 0 || SameCells(alias, copy) != 1) return -1;
        return unchecked(alias.GetLowerBound(0) ^ (alias.GetUpperBound(0) + alias.Length +
            alias.GetLowerBound(1) * x + alias.GetUpperBound(1) * y + alias.GetLength(2) * 43));
    }

    public static int EmptyMatrixClear(int x, int y)
    {
        var source = Bounded(-3, 0, -7, 4);
        var copy = CloneMatrixCells(source);
        int index = unchecked(x - 4);
        int count = unchecked(y - 1);
        var alias = ClearCells(copy, index, count);
        return alias.GetUpperBound(0) + 19 * alias.GetLength(1) + 23 * alias.Length;
    }

    public static int VectorCloneIdentity(int x, int y)
    {
        int[] source = new int[] { x, y };
        var alias = Relay(source);
        var copy = (int[])alias.Clone();
        var empty = System.Array.Empty<int>();
        if (source == copy || source == source.Clone() || empty == empty.Clone()) return -1;
        if (alias != source || SameCells(copy, alias) != 0 || SameCells(source, alias) != 1) return -2;
        var other = (int[])ClearCells(copy, 1, 1);
        other[0] ^= 29;
        return unchecked(source[0] * 7 + copy[0] * 11 + source[1] * 13 + copy[1]);
    }

    private static Payload[] ClonePayloads(Payload[] source)
    {
        var copy = (Payload[])source.Clone();
        System.GC.Collect();
        return copy;
    }

    public static int ShallowPayloads(int x, int y)
    {
        var source = Pair(x, y);
        var copy = ClonePayloads(source);
        if (source == copy || source[0].Owner != copy[0].Owner ||
            source[1].Values != copy[1].Values) return -1;
        copy[0].Tag = copy[0].Tag ^ 127;
        copy[0].Owner.Code = copy[0].Owner.Code + 17;
        source[1].Values[1] ^= 29;
        copy[1].Name = "replacement";
        System.GC.Collect();
        return unchecked(Score(source[0]) + 3 * Score(copy[0]) +
            7 * Score(source[1]) + 11 * Score(copy[1]) + 13 * Empty(copy[2]));
    }

    private static Parcel[] CloneParcels(Parcel[] source)
    {
        var copy = (Parcel[])source.Clone();
        System.GC.Collect();
        return copy;
    }

    public static int ShallowParcels(int x, int y)
    {
        var source = Parcels(x, y);
        source[1].Item = Make(y, x);
        var copy = CloneParcels(source);
        ref Payload held = ref copy[0].Item;
        held.Values[1] = y ^ 43;
        held.Tag = x + 17;
        int first = Score(held);
        System.Array.Clear(copy, 0, 1);
        System.GC.Collect();
        int second = Score(copy[1].Item);
        System.Array.Clear(copy);
        return unchecked(first + 3 * second + 7 * Score(source[0].Item) +
            11 * Score(source[1].Item) + 13 * Empty(held) + 17 * Empty(copy[1].Item));
    }

    public static int EmptyStructIdentity(int x, int y)
    {
        var source = new Payload[0];
        var copy = ClonePayloads(source);
        System.Array.Clear(copy, 0, 0);
        if (source == copy || source.Clone() is Parcel[]) return -1;
        try { return ((Parcel[])source.Clone()).Length; }
        catch (System.InvalidCastException) { return unchecked(x + 13 * y); }
    }

    public static int ClearPayloadRange(int x, int y)
    {
        var source = Pair(x, y);
        var copy = ClonePayloads(source);
        int status = 0;
        try { System.Array.Clear(copy, x, y); }
        catch (System.IndexOutOfRangeException) { status = 43; }
        System.GC.Collect();
        int first = copy[0].Owner == null ? Empty(copy[0]) : Score(copy[0]);
        int second = copy[1].Owner == null ? Empty(copy[1]) : Score(copy[1]);
        return unchecked(status + 11 * first + 19 * second + 31 * Score(source[1]));
    }

    private static System.Array CloneCells(System.Array source)
    {
        var copy = (System.Array)source.Clone();
        System.GC.Collect();
        return copy;
    }

    public static int ErasedClone(int x, int y)
    {
        var matrix = Bounded(int.MinValue, 2, -2, 2);
        matrix[int.MinValue, -1] = x;
        var vector = new int[] { x, y };
        var other = CloneCells(matrix);
        var copy = CloneCells(vector);
        if (other is int[] || copy is int[,] || SameCells(other, copy) != 0) return -1;
        System.Array.Clear(matrix, int.MinValue + 1, 1);
        System.Array.Clear(vector);
        return unchecked(((int[,])other)[int.MinValue, -1] + 5 * matrix[int.MinValue, -1] +
            13 * ((int[])copy)[1] + 19 * vector[1] + 23 * other.GetLowerBound(1));
    }

    public static int NullArrayOperations(int x, int y)
    {
        Payload[] values = x < 0 ? null : Pair(x, y);
        int status = 0;
        try { status = ClonePayloads(values).Length; }
        catch (System.NullReferenceException) { status = 13; }
        try { System.Array.Clear(values, 1, 0); }
        catch (System.ArgumentNullException) { status += 23; }
        try { return CloneCells(null).Length; }
        catch (System.NullReferenceException) { return unchecked(37 * status + y); }
    }

    private static Payload[,] CopyGrid(Payload[,] source)
    {
        var copy = (Payload[,])source.Clone();
        System.GC.Collect();
        return copy;
    }

    public static int StructGridCopy(int x, int y)
    {
        var source = new Payload[2, 3];
        source[0, 2] = Make(x, y);
        source[1, 0] = Make(y, x);
        var copy = CopyGrid(source);
        if (source == copy || source.Clone() is Payload[] || source.Clone() is Parcel[,]) return -1;
        Payload captured = source[0, 2];
        captured.Tag = x ^ 13;
        ref Payload held = ref copy[0, 2];
        held.Tag = y ^ 29;
        held.Owner.Code = x + 43;
        copy[1, 0].Values[1] = y - 11;
        System.GC.Collect();
        return unchecked(Score(source[0, 2]) + 3 * Score(held) + 7 * Score(captured) +
            13 * Score(source[1, 0]) + 19 * Empty(copy[0, 0]) + 31 * copy.Length);
    }

    private static Parcel[,,] CopyBox(Parcel[,,] source)
    {
        var copy = (Parcel[,,])source.Clone();
        System.GC.Collect();
        return copy;
    }

    public static int StructCubeClear(int x, int y)
    {
        var cells = new Parcel[2, 2, 3];
        cells[0, 1, 2].Item = Make(x, y);
        cells[1, 0, 0].Item = Make(y, x);
        cells[1, 0, 1].Item = Make(~x, ~y);
        var copy = CopyBox(cells);
        ref Payload held = ref copy[0, 1, 2].Item;
        held.Values[1] = x ^ 23;
        System.Array.Clear(copy, 5, 2);
        System.GC.Collect();
        int score = unchecked(Empty(held) + 3 * Empty(copy[1, 0, 0].Item) +
            7 * Score(copy[1, 0, 1].Item) + 11 * Score(cells[0, 1, 2].Item));
        System.Array.Clear(copy);
        return unchecked(score + 17 * Empty(copy[1, 0, 1].Item) + 19 * Score(cells[1, 0, 0].Item));
    }

    public static int EmptyStructGrid(int x, int y)
    {
        var source = new Payload[x & 3, 0];
        var copy = CopyGrid(source);
        System.Array.Clear(copy, 0, 0);
        if (copy == source || copy.Clone() is Payload[,,]) return -1;
        return unchecked(copy.Rank + 3 * copy.Length + 5 * copy.GetLength(0) +
            7 * copy.GetUpperBound(1) + 11 * copy.GetLowerBound(0) + y);
    }

    public static int GridRead(int x, int y)
    {
        var cells = new Payload[2, 3];
        Payload value = cells[x, y];
        return Empty(value);
    }

    public static int GridWrite(int x, int y)
    {
        var cells = new Payload[3, 2];
        cells[x, y] = Make(x, y);
        return Score(cells[x, y]);
    }

    public static int GridAddress(int x, int y)
    {
        Payload[,] cells = y < 0 ? null : new Payload[2, 2];
        ReplaceAt(ref cells[x, y], x, y);
        return Score(cells[x, y]);
    }

    // verify.py replaces the rank-four Payload TypeSpec with rank two.
    private static Payload[,] BoundedGrid(int first, int rows, int second, int columns) =>
        (Payload[,])(System.Array)new Payload[first, rows, second, columns];

    public static int StructGridOrigins(int x, int y)
    {
        var source = BoundedGrid(x, 2, y, 3);
        source[x, y + 2] = Make(x, y);
        source[x + 1, y] = Make(y, x);
        var copy = CopyGrid(source);
        ref Payload held = ref copy[x + 1, y];
        held.Values[1] = 31;
        System.Array.Clear(copy, unchecked(x + 2), 2);
        System.GC.Collect();
        return unchecked(Empty(held) + 3 * Empty(copy[x, y + 2]) + 7 * Score(source[x + 1, y]) +
            11 * copy.GetLowerBound(0) + 13 * copy.GetUpperBound(1) + 17 * (int)copy.GetLongLength(1));
    }

    public static int StructGridLengths(int x, int y)
    {
        int rows = x < 0 ? -1 : x & 3;
        int columns = y < 0 ? -1 : y & 3;
        var source = BoundedGrid(int.MinValue, rows, -5, columns);
        var copy = CopyGrid(source);
        System.Array.Clear(copy, int.MinValue, 0);
        return unchecked(copy.GetUpperBound(0) ^ copy.GetUpperBound(1) ^
            (17 * copy.GetLength(0) + 19 * copy.GetLength(1) + 23 * (int)copy.LongLength));
    }

    public static int StructGridClearRange(int x, int y)
    {
        var cells = BoundedGrid(-2, 2, -7, 3);
        cells[-2, -5] = Make(x, y);
        cells[-1, -7] = Make(y, x);
        ref Payload held = ref cells[-2, -5];
        int status = 0;
        try { System.Array.Clear(cells, x, y); }
        catch (System.IndexOutOfRangeException) { status = 37; }
        System.GC.Collect();
        Payload next = cells[-1, -7];
        int a = held.Owner == null ? Empty(held) : Score(held);
        int b = next.Owner == null ? Empty(next) : Score(next);
        return unchecked(status + 3 * a + 7 * b);
    }

    public static int MatrixCopyRange(int x, int y)
    {
        var source = Bounded(-2, 2, 7, 3);
        var target = Bounded(1, 3, -5, 2);
        source[-2, 7] = 1;
        source[-2, 8] = 2;
        source[-2, 9] = 4;
        source[-1, 7] = 8;
        source[-1, 8] = 16;
        source[-1, 9] = 32;
        System.Array.Copy(source, x, target, 1, y);
        return target[1, -5] + 3 * target[1, -4] + 5 * target[2, -5] +
            7 * target[2, -4] + 11 * target[3, -5] + 13 * target[3, -4];
    }

    public static int MatrixCopyFrames(int x, int y)
    {
        var source = Bounded(-7, 2, 1, 3);
        var target = Bounded(int.MinValue, 3, -2, 2);
        source[-7, 3] = x;
        source[-6, 1] = y;
        source[-6, 3] = 43;
        System.Array.Copy(Relay(source), Relay(target), 6);
        int first = target[int.MinValue + 1, -2];
        System.Array.Copy(target, (long)int.MinValue + 2, source, -7L, 4L);
        System.GC.Collect();
        return unchecked(first + 3 * source[-7, 1] + 7 * source[-7, 2] +
            17 * source[-6, 1] + 23 * target[int.MinValue + 1, -1]);
    }

    public static int GridCopyRange(int x, int y)
    {
        var source = BoundedGrid(-7, 2, 1, 3);
        var target = BoundedGrid(-2, 3, -5, 2);
        source[-7, 3] = Make(x, y);
        source[-6, 1] = Make(y, x);
        target[-2, -5] = Make(43, 71);
        ref Payload held = ref target[-2, -5];
        System.Array.Copy(source, -5, target, x, y);
        System.GC.Collect();
        int a = held.Owner == null ? Empty(held) : Score(held);
        int b = target[-1, -4].Owner == null ? Empty(target[-1, -4]) : Score(target[-1, -4]);
        int c = target[0, -5].Owner == null ? Empty(target[0, -5]) : Score(target[0, -5]);
        return unchecked(a + 7 * b + 13 * c);
    }

    public static int GridCopyAliases(int x, int y)
    {
        var source = BoundedGrid(-3, 2, 1, 3);
        var target = BoundedGrid(4, 3, 2, 2);
        source[-3, 3] = Make(x, y);
        source[-2, 1] = Make(y, x);
        System.Array.Copy(source, target, 6);
        ref Payload held = ref target[5, 3];
        System.Array.ConstrainedCopy(target, 6, target, 7, 3);
        held.Tag = x ^ 47;
        held.Values[1] = y + 13;
        System.GC.Collect();
        int before = Score(held);
        System.Array.Copy(target, 7L, target, 6L, 3L);
        return unchecked(before + 3 * Score(held) + 7 * Score(target[5, 2]) +
            13 * Score(source[-3, 3]) + 17 * Score(source[-2, 1]));
    }

    public static int CopyWrongRank(int x, int y)
    {
        var source = BoundedGrid(-3, 2, 1, 3);
        if (x < 0) System.Array.Copy(source, new Payload[6], y);
        return x ^ y;
    }

    public static int CopyWrongElement(int x, int y)
    {
        var source = BoundedGrid(-3, 2, 1, 3);
        if (x < 0) System.Array.Copy(source, new Parcel[3, 2], y);
        return x ^ y;
    }

    public static int MatrixEnumeration(int x, int y)
    {
        var cells = Bounded(-3, 2, 5, 2);
        cells[-3, 5] = x;
        cells[-2, 5] = y;
        var cursor = cells.GetEnumerator();
        int score = 0;
        while (cursor.MoveNext()) score = unchecked(score * 7 + (int)cursor.Current);
        cursor.Reset();
        cells[-3, 5] = y ^ 29;
        if (!cursor.MoveNext()) return -1;
        return unchecked(score + 31 * (int)cursor.Current);
    }

    public static int GridEnumeration(int x, int y)
    {
        var cells = BoundedGrid(-3, 2, 5, 2);
        cells[-3, 5] = Make(x, y);
        cells[-2, 5] = Make(y, x);
        var cursor = cells.GetEnumerator();
        if (!cursor.MoveNext()) return -1;
        object boxed = cursor.Current;
        cells[-3, 5].Tag = y ^ 71;
        System.GC.Collect();
        int result = unchecked(Score((Payload)boxed) + 3 * Score((Payload)cursor.Current));
        while (cursor.MoveNext())
        {
            var item = (Payload)cursor.Current;
            result = unchecked(result * 11 + (item.Owner == null ? Empty(item) : Score(item)));
        }
        cursor.Reset();
        if (!cursor.MoveNext()) return -2;
        return unchecked(result + 13 * Score((Payload)cursor.Current));
    }

    private static Payload[,] CursorSource(int x, int y)
    {
        var cells = BoundedGrid(-2, 2, 5, 1);
        cells[-1, 5] = Make(x, y);
        return cells;
    }

    public static int GridCursorOwner(int x, int y)
    {
        var cursor = CursorSource(x, y).GetEnumerator();
        System.GC.Collect();
        if (!cursor.MoveNext() || !cursor.MoveNext()) return -1;
        return Score((Payload)cursor.Current);
    }

    public static int EmptyGridEnumeration(int x, int y)
    {
        var cells = new Parcel[2, 0, 3];
        var cursor = cells.GetEnumerator();
        int flags = 0;
        try { _ = cursor.Current; }
        catch (System.InvalidOperationException) { flags = 1; }
        if (cursor.MoveNext() || cursor.MoveNext()) return -1;
        try { _ = cursor.Current; }
        catch (System.InvalidOperationException) { flags += 2; }
        cursor.Reset();
        return cursor.MoveNext() ? -2 : unchecked(x + flags * y);
    }

    public static int GridCopyPreserve(int x, int y)
    {
        var source = BoundedGrid(-2, 2, 5, 2);
        var target = BoundedGrid(-1, 2, 5, 2);
        source[-2, 5] = Make(1, x);
        source[-2, 6] = Make(2, y);
        source[-1, 5] = Make(3, x);
        source[-1, 6] = Make(4, y);
        target[-1, 5] = Make(5, x);
        target[-1, 6] = Make(6, y);
        target[0, 5] = Make(7, x);
        target[0, 6] = Make(8, y);
        ref Payload alias = ref target[-1, 6];
        int status = 0;
        try { System.Array.ConstrainedCopy(source, x, target, y, 2); }
        catch (System.ArgumentOutOfRangeException) { status = 37; }
        catch (System.ArgumentException) { status = 41; }
        System.GC.Collect();
        return unchecked(status + Score(target[-1, 5]) + 3 * Score(alias) +
            7 * Score(target[0, 5]) + 11 * Score(target[0, 6]));
    }

    public static int EmptyGridCopy(int x, int y)
    {
        var source = BoundedGrid(int.MinValue, 2, -3, 0);
        var target = BoundedGrid(-7, 0, 1, 3);
        System.Array.Copy(source, target, 0);
        System.Array.Copy(source, (long)int.MinValue, target, -7L, 0L);
        int status = 0;
        try { System.Array.Copy(source, (long)x + int.MinValue, target, -7L, y); }
        catch (System.ArgumentOutOfRangeException) { status = 43; }
        catch (System.ArgumentException) { status = 47; }
        return unchecked(status + source.GetUpperBound(0) + target.GetLowerBound(0) + x);
    }

    public static int VectorBoxEnumeration(int x, int y)
    {
        var cursor = Pair(x, y).GetEnumerator();
        System.GC.Collect();
        if (!cursor.MoveNext()) return -1;
        object first = cursor.Current;
        object second = cursor.Current;
        if (object.ReferenceEquals(first, second)) return -2;
        Payload copy = (Payload)first;
        copy.Tag = 47;
        copy.Owner.Code = x ^ 41;
        System.GC.Collect();
        if (!cursor.MoveNext()) return -3;
        return unchecked(Score(copy) + 7 * Score((Payload)second) + 13 * Score((Payload)cursor.Current));
    }

    public static int NullGridCopy(int x, int y)
    {
        Payload[,] source = x < 0 ? null : BoundedGrid(-7, 2, 1, 3);
        int[,] target = y < 0 ? null : Bounded(-2, 2, 1, 3);
        try { System.Array.Copy(source, target, 0); }
        catch (System.ArgumentNullException) { return x ^ y; }
        catch (System.ArrayTypeMismatchException) { return unchecked(17 * x + y); }
        return -1;
    }

    private static long[,] BoundedLong(int lower, int rows, int column, int columns) =>
        (long[,])(System.Array)new long[lower, rows, column, columns];

    private static ulong[,] BoundedUnsigned(int lower, int rows, int column, int columns) =>
        (ulong[,])(System.Array)new ulong[lower, rows, column, columns];

    private static long Pack(int high, int low) => ((long)high << 32) | (uint)low;
    private static int Fold(long value) => unchecked((int)(value >> 32) * 31 + (int)value);

    public static int WideRead(int x, int y)
    {
        var values = BoundedLong(-1, 3, -2, 4);
        values[-1, -2] = long.MinValue + y;
        values[0, 1] = Pack(x, y);
        values[1, 0] = long.MaxValue - x;
        return Fold(values[x, y]);
    }

    public static int WideWrite(int x, int y)
    {
        var values = BoundedUnsigned(-1, 3, -2, 4);
        values[x, y] = unchecked((ulong)Pack(y, x) ^ 0x8080808080808080UL);
        return Fold((long)values[x, y]);
    }

    public static int WideSetGet(int x, int y)
    {
        var values = BoundedLong(-3, 2, 5, 3);
        var alias = Relay(values);
        if (alias != values || alias.SyncRoot != values) return -1;
        alias.SetValue(Pack(x, y), -3, 7);
        alias.SetValue(Pack(y, x), -2L, 5L);
        object first = alias.GetValue(-3, 7);
        object other = alias.GetValue(-3, 7);
        if (object.ReferenceEquals(first, other)) return -2;
        alias.SetValue(null, -3, 7);
        System.GC.Collect();
        return unchecked(Fold((long)first) + 3 * Fold(values[-3, 7]) + 7 * Fold((long)alias.GetValue(-2L, 5L)));
    }

    public static int WideCube(int x, int y)
    {
        var values = new ulong[2, 3, 2];
        values[1, 2, 1] = unchecked((ulong)Pack(x, y));
        var cells = Relay(values);
        var indices = new long[3];
        indices[0] = 1;
        indices[1] = 2;
        indices[2] = 1;
        object before = cells.GetValue(indices);
        cells.SetValue(unchecked((ulong)Pack(y, x)), indices);
        System.GC.Collect();
        return unchecked(Fold((long)(ulong)before) + 5 * Fold((long)values[1, 2, 1]) + cells.Rank);
    }

    private static long[,] WideClone(System.Array cells) => (long[,])cells.Clone();

    public static int WideOverlap(int x, int y)
    {
        var source = BoundedLong(-7, 2, -2, 3);
        source[-7, -2] = Pack(x, y);
        source[-7, -1] = Pack(y, x);
        source[-7, 0] = long.MaxValue;
        source[-6, -2] = long.MinValue;
        var clone = WideClone(Relay(source));
        if (clone == source || clone.GetLowerBound(0) != -7) return -1;
        System.Array.Copy(clone, -7, clone, -6, 4);
        System.GC.Collect();
        int result = Fold(clone[-7, -1]) + 3 * Fold(clone[-7, 0]) + 5 * Fold(clone[-6, -2]);
        System.Array.ConstrainedCopy(clone, -6, clone, -7, 4);
        System.Array.Clear(clone, -5, 2);
        return unchecked(result + Fold(clone[-7, -2]) + 7 * Fold(clone[-7, -1]) +
            11 * Fold(clone[-7, 0]) + 13 * Fold(clone[-6, -2]) + 17 * Fold(source[-6, -2]));
    }

    public static int WideCursor(int x, int y)
    {
        var cells = BoundedUnsigned(int.MinValue, 2, -3, 2);
        cells[int.MinValue, -3] = unchecked((ulong)Pack(x, y));
        cells[int.MinValue + 1, -3] = ulong.MaxValue;
        var cursor = Relay(cells).GetEnumerator();
        if (!cursor.MoveNext()) return -1;
        object first = cursor.Current;
        cells[int.MinValue, -3] = unchecked((ulong)Pack(y, x));
        System.GC.Collect();
        int score = Fold((long)(ulong)first) + 7 * Fold((long)(ulong)cursor.Current);
        while (cursor.MoveNext()) score = unchecked(score * 11 + Fold((long)(ulong)cursor.Current));
        cursor.Reset();
        if (!cursor.MoveNext()) return -2;
        return unchecked(score + 13 * Fold((long)(ulong)cursor.Current));
    }

    public static int WideTypes(int x, int y)
    {
        var signed = Relay(BoundedLong(-3, 2, -5, 3));
        var unsigned = Relay(BoundedUnsigned(-3, 2, -5, 3));
        int mask = 0;
        if (signed is long[,] && !(signed is int[,])) mask |= 1;
        if (unsigned is ulong[,] && !(unsigned is long[,,])) mask |= 2;
        if (signed.GetType() == typeof(long[,]) && unsigned.GetType() == typeof(ulong[,])) mask |= 4;
        if (signed.GetType() != unsigned.GetType() && signed is ulong[,]) mask |= 8;
        return unchecked(mask + x * y);
    }

    public static int WideEmpty(int x, int y)
    {
        var source = BoundedLong(int.MinValue, 2, 3, 0);
        var target = WideClone(source);
        if (source == target || target.GetEnumerator().MoveNext()) return -1;
        System.Array.Copy(source, target, 0);
        System.Array.Clear(target, int.MinValue, 0);
        return unchecked(source.Length + target.GetUpperBound(0) + x + y);
    }

    public static int WideRange(int x, int y)
    {
        var source = BoundedLong(-2, 2, 1, 3);
        var target = BoundedLong(-3, 3, -5, 2);
        source[-2, 2] = Pack(x, y);
        source[-1, 1] = Pack(y, x);
        System.Array.Copy(source, x, target, -3, y);
        return unchecked(Fold(target[-3, -5]) + 7 * Fold(target[-3, -4]) + 13 * Fold(target[-2, -4]));
    }

    public static int WideFactory(int x, int y)
    {
        var lengths = new int[] { 2, 3 };
        var lowers = new int[] { -3, -7 };
        var cells = System.Array.CreateInstance(typeof(long), lengths, lowers);
        cells.SetValue(Pack(x, y), -2, -6);
        var matrix = (long[,])Relay(cells);
        matrix[-3, -5] = Pack(y, x);
        return unchecked(Fold(matrix[-2, -6]) + 3 * Fold((long)cells.GetValue(-3, -5)) +
            5 * cells.GetLowerBound(0) + cells.GetUpperBound(1));
    }

    public static int WideWiden(int x, int y)
    {
        var cells = Relay(BoundedLong(-2, 2, 0, 2));
        cells.SetValue(x, -2, 0);
        cells.SetValue(unchecked((uint)y), -1, 1);
        var other = Relay(BoundedUnsigned(-2, 2, 0, 2));
        other.SetValue(unchecked((uint)x), -2, 0);
        int status = 0;
        try { other.SetValue(y, -2, 0); }
        catch (System.ArgumentException) { status = 3; }
        try { cells.SetValue(unchecked((ulong)Pack(x, y)), -2, 0); }
        catch (System.ArgumentException) { status += 5; }
        try { cells.SetValue("value", -1, 1); }
        catch (System.InvalidCastException) { status += 7; }
        System.GC.Collect();
        return unchecked(status + Fold((long)cells.GetValue(-2, 0)) + 3 * Fold((long)cells.GetValue(-1, 1)) +
            7 * Fold((long)(ulong)other.GetValue(-2, 0)));
    }

    public static int WideReinterpret(int x, int y)
    {
        var signed = BoundedLong(-3, 2, -5, 3);
        signed[-3, -5] = Pack(x, y);
        var alias = (ulong[,])Relay(signed);
        alias[-3, -4] = unchecked((ulong)Pack(y, x));
        var target = BoundedUnsigned(-7, 3, 0, 2);
        System.Array.Copy(signed, target, 6);
        System.GC.Collect();
        var cell = Relay(alias).GetValue(-3, -4);
        return unchecked(Fold((long)alias[-3, -5]) + 3 * Fold(signed[-3, -4]) +
            7 * Fold((long)target[-7, 0]) + 11 * Fold((long)target[-7, 1]) + 17 * Fold((long)cell));
    }

    public static int WideClear(int x, int y)
    {
        var values = BoundedUnsigned(-2, 2, 5, 2);
        values[-2, 5] = unchecked((ulong)Pack(x, y));
        values[-1, 6] = unchecked((ulong)Pack(y, x));
        int status = 0;
        try { System.Array.Clear(values, x, y); }
        catch (System.IndexOutOfRangeException) { status = 11; }
        int result = Fold((long)values[-2, 5]) + 3 * Fold((long)values[-1, 6]);
        System.Array.Clear(values);
        return unchecked(status + result + 17 * Fold((long)values[-2, 5]) + 19 * Fold((long)values[-1, 6]));
    }

    private static void ReplaceWide(ref long cell, long next, out long saved)
    {
        saved = cell;
        System.GC.Collect();
        cell = next;
    }

    private static void MixWide(in ulong input, ref ulong target, out ulong previous)
    {
        previous = target;
        target = unchecked(target + input);
        System.GC.Collect();
        target ^= input;
    }

    public static int SignedAddress(int x, int y)
    {
        var values = BoundedLong(-1, 3, -2, 4);
        values[0, 1] = long.MinValue;
        values[-1, -2] = long.MaxValue;
        ref long cell = ref values[x, y];
        ReplaceWide(ref cell, Pack(x, y), out long old);
        return unchecked(Fold(old) + 3 * Fold(values[x, y]) + 7 * Fold(cell));
    }

    public static int UnsignedAddress(int x, int y)
    {
        ulong[,] values = y == 7 ? null : BoundedUnsigned(-2, 4, -1, 3);
        ref ulong cell = ref values[x, y];
        cell = unchecked((ulong)Pack(y, x));
        MixWide(in cell, ref cell, out ulong before);
        return unchecked(Fold((long)before) + 5 * Fold((long)cell) + 11 * Fold((long)values[x, y]));
    }

    public static int EmptyWideAddress(int x, int y)
    {
        var cells = new long[2, 0, 3];
        if (x < 0)
        {
            ref long cell = ref cells[0, 0, y];
            cell = Pack(x, y);
            return Fold(cell);
        }
        return x ^ y;
    }

    private static ref long WideAt(long[,] source, int row, int column) =>
        ref source[row, column];

    private static ref long ForwardWide(ref long source) => ref source;

    private static ref long TemporaryCell(int x, int y)
    {
        var cells = BoundedLong(int.MinValue, 2, 7, 2);
        cells[int.MinValue + 1, 8] = Pack(x, y);
        return ref ForwardWide(ref WideAt(cells, int.MinValue + 1, 8));
    }

    public static int WideBorrowLifetime(int x, int y)
    {
        ref long held = ref TemporaryCell(x, y);
        var extra = new long[3, 4, 2];
        extra[2, 3, 1] = Pack(y, x);
        for (int i = 0; i < 18; ++i)
        {
            var scratch = new long[2, 3];
            scratch[1, 2] = i;
            if (scratch[1, 2] != i) return -1;
        }
        System.GC.Collect();
        ReplaceWide(ref held, extra[2, 3, 1], out long before);
        return unchecked(Fold(before) + 3 * Fold(held) + 7 * Fold(extra[2, 3, 1]));
    }

    public static int WideBorrowOverlap(int x, int y)
    {
        var cells = BoundedLong(-5, 2, 3, 3);
        var other = WideClone(cells);
        ref long first = ref cells[-5, 5];
        ref long second = ref cells[-4, 3];
        ref long cloned = ref other[-4, 3];
        first = Pack(x, y);
        second = Pack(y, x);
        System.Array.Copy(cells, -3, cells, -2, 3);
        int score = Fold(second);
        System.Array.Copy(cells, other, 6);
        first ^= 0x1111222233334444L;
        System.Array.Clear(cells, -2, 1);
        System.GC.Collect();
        return unchecked(score + 3 * Fold(first) + 7 * Fold(second) + 11 * Fold(cloned));
    }

    private static ref ulong ReturnWide(ulong[,,] cells) => ref cells[1, 2, 1];

    public static int CubeBorrow(int x, int y)
    {
        var cells = new ulong[2, 3, 2];
        ref ulong held = ref ReturnWide(cells);
        held = unchecked((ulong)Pack(y, x));
        cells[0, 2, 1] = unchecked((ulong)Pack(x, y));
        MixWide(in cells[0, 2, 1], ref held, out cells[1, 0, 1]);
        return unchecked(Fold((long)cells[1, 2, 1]) + 7 * Fold((long)cells[1, 0, 1]));
    }

    public static int BorrowCrossSign(int x, int y)
    {
        var original = BoundedUnsigned(-1, 2, 3, 2);
        var view = (long[,])Relay(original);
        original[0, 4] = unchecked((ulong)Pack(x, y));
        ReplaceWide(ref view[0, 4], Pack(y, x), out long before);
        return unchecked(Fold(before) + 3 * Fold((long)original[0, 4]) +
            7 * Fold((long)(ulong)Relay(view).GetValue(0, 4)));
    }

    public static int WideChoice(int x, int y)
    {
        var cells = BoundedLong(-3, 2, 5, 2);
        cells[-3, 6] = Pack(x, y);
        cells[-2, 5] = Pack(y, x);
        ref long selected = ref (x < y ? ref cells[-3, 6] : ref cells[-2, 5]);
        selected ^= long.MinValue;
        ReplaceWide(ref selected, Pack(x ^ 71, y ^ 23), out long before);
        return unchecked(Fold(before) + 3 * Fold(cells[-3, 6]) + 11 * Fold(cells[-2, 5]));
    }

    public static int WideVector(int x, int y)
    {
        var cells = new long[3];
        ref long selected = ref cells[x];
        selected = Pack(x, y);
        ReplaceWide(ref selected, Pack(y, x), out long before);
        return unchecked(Fold(before) + 7 * Fold(cells[x]));
    }

    private static ref ulong ForwardUnsigned(ref ulong source) => ref source;

    public static int WideRefTypes(int x, int y)
    {
        var first = BoundedLong(-3, 2, 3, 2);
        var second = BoundedUnsigned(-1, 2, 1, 2);
        ref long signed = ref ForwardWide(ref first[-2, 3]);
        ref ulong unsigned = ref ForwardUnsigned(ref second[-1, 2]);
        signed = Pack(x, y);
        unsigned = unchecked((ulong)Pack(y, x));
        System.GC.Collect();
        return unchecked(Fold(signed) + 7 * Fold((long)unsigned) +
            11 * Fold(first[-2, 3]) + 13 * Fold((long)second[-1, 2]));
    }

    public static int VectorAndMatrix(int x, int y)
    {
        var vector = new long[2];
        var matrix = BoundedLong(-1, 2, 3, 2);
        vector[1] = Pack(x, y);
        matrix[0, 3] = Pack(y, x);
        ref long selected = ref (x < 0 ? ref matrix[0, 3] : ref vector[1]);
        ReplaceWide(ref selected, Pack(x ^ 7, y ^ 13), out long saved);
        return unchecked(Fold(saved) + 5 * Fold(vector[1]) + 11 * Fold(matrix[0, 3]));
    }

    public static int WideBorrowCatch(int x, int y)
    {
        var values = BoundedLong(-1, 2, 5, 2);
        ref long cell = ref values[-1, 5];
        cell = Pack(x, y);
        int result = 0;
        try { ReplaceWide(ref values[x, y + 5], Pack(y, x), out cell); }
        catch (System.IndexOutOfRangeException)
        {
            System.GC.Collect();
            result = Fold(cell);
            cell ^= long.MinValue;
        }
        return unchecked(result + 7 * Fold(values[-1, 5]) + 11 * Fold(cell));
    }

    private static System.Array SeedGrid(int x, int y)
    {
        var cells = BoundedGrid(-5, 2, 7, 3);
        cells[-5, 7] = Make(x, y);
        cells[-4, 8] = Make(~y, x);
        return cells;
    }

    private static Payload[,] RestoreGrid(System.Array cells) => (Payload[,])cells;

    public static int ErasedGridClone(int x, int y)
    {
        var original = SeedGrid(x, y);
        var clone = CloneCells(original);
        System.GC.Collect();
        var source = RestoreGrid(original);
        var copy = RestoreGrid(clone);
        if (source == copy || clone.GetLowerBound(0) != -5 || clone.GetLowerBound(1) != 7 ||
            clone.GetLength(0) != 2 || clone.GetLength(1) != 3 || clone.Length != 6) return -1;
        copy[-5, 7].Tag = ~x;
        copy[-5, 7].Stamp = Pack(y, x);
        source[-5, 7].Values[0] = ~y;
        copy[-5, 7].Owner.Code = x - y;
        source[-4, 8] = default;
        System.GC.Collect();
        return Score(source[-5, 7]) + 3 * Score(copy[-5, 7]) + 5 * Score(copy[-4, 8])
            + 7 * Empty(source[-4, 8]);
    }

    private static System.Array RepackGrid(System.Array source)
    {
        System.Array target = BoundedGrid(3, 3, -9, 2);
        System.Array.Copy(source, -5, target, 4, 5);
        System.Array.Clear(source);
        return target;
    }

    public static int ErasedGridTransfer(int x, int y)
    {
        var source = SeedGrid(x, y);
        var target = RepackGrid(source);
        System.GC.Collect();
        var result = RestoreGrid(target);
        return Empty(RestoreGrid(source)[-5, 7]) + Score(result[3, -8]) * 11
            + Score(result[5, -8]) * 13 + target.GetUpperBound(1);
    }

    private static System.Array ChooseGrid(int x, int y)
    {
        if (x == 0) return new Parcel[2, 3];
        if (x == 2) return new Payload[2, 3, 1];
        if (x < 0) return Pair(x, y);
        if (x == 7) return new int[2, 3];
        if (x == 31) return null;
        return SeedGrid(x, y);
    }

    public static int ErasedGridCast(int x, int y)
    {
        var cells = RestoreGrid(ChooseGrid(x, y));
        return cells == null ? x + y : Score(cells[-5, 7]);
    }

    public static int ErasedGridTypes(int x, int y)
    {
        var original = ChooseGrid(x, y);
        if (original == null) return original is Payload[,] ? -1 : x;
        var copy = CloneCells(original);
        if (copy.GetType() != original.GetType() || copy == original) return -2;
        if (copy is Payload[,] grid) return Score(grid[-4, 8]);
        if (copy is Parcel[,]) return copy.GetLength(1) + x;
        if (copy is Payload[,,]) return copy.Rank + y;
        if (copy is Payload[] vector) return Score(vector[0]);
        if (copy is int[,]) return copy.Length + y;
        return -3;
    }

    public static int ErasedGridNull(int x, int y)
    {
        System.Array source = y < 0 ? null : SeedGrid(x, y);
        return Score(RestoreGrid(CloneCells(source))[-5, 7]);
    }

    public static int ErasedVectorClone(int x, int y)
    {
        var source = Pair(x, y);
        var copy = CloneCells(source);
        System.GC.Collect();
        var values = (Payload[])copy;
        values[1].Stamp = Pack(x, y);
        values[1].Values[1] = x - 3;
        if (copy.GetType() != typeof(Payload[]) || copy.Rank != 1 || copy.GetLowerBound(0) != 0 ||
            copy.GetUpperBound(0) != 2 || copy.LongLength != 3 || copy.GetLongLength(0) != 3) return -1;
        return Score(source[1]) + 7 * Score(values[1]);
    }

    public static int ErasedGridEmpty(int x, int y)
    {
        var copy = CloneCells(BoundedGrid(int.MinValue, 2, -7, 0));
        if (copy is not Payload[,] || copy is Payload[] || copy is Parcel[,]) return -1;
        return copy.GetLowerBound(0) + copy.GetUpperBound(1) + copy.Length + x + y;
    }

    public static int ErasedGridEnumeration(int x, int y)
    {
        var enumerator = CloneCells(SeedGrid(x, y)).GetEnumerator();
        System.GC.Collect();
        if (!enumerator.MoveNext()) return -1;
        var value = (Payload)enumerator.Current;
        value.Tag = ~x;
        value.Owner.Code = x ^ y;
        return Score(value) + 11 * Score((Payload)enumerator.Current);
    }

    private static System.Array CloneConcrete(Payload[,] source) => (System.Array)source.Clone();

    public static int ErasedGridRecast(int x, int y)
    {
        var source = RestoreGrid(SeedGrid(x, y));
        var alias = Relay(source);
        var clone = CloneConcrete(source);
        if (source != alias || alias != source || clone == source || source == clone) return -1;
        if (clone is Payload[] || clone is Parcel[,] || clone is Payload[,,]) return -2;
        if (clone is not Payload[,]) return -3;
        ref Payload held = ref source[-5, 7];
        var copy = RestoreGrid(clone);
        System.Array.Copy(clone, -5, alias, -4, 5);
        copy[-5, 7].Tag = x;
        held.Tag = y;
        System.GC.Collect();
        return Score(held) + 3 * Score(source[-5, 8]) + 7 * Score(copy[-5, 7]);
    }

    private static int ReadDimension(System.Array cells, int dimension) => cells.GetLength(dimension);

    public static int ErasedDimension(int x, int y)
    {
        System.Array cells;
        if (x < 0) cells = Pair(x, y);
        else cells = SeedGrid(x, y);
        return ReadDimension(cells, y);
    }

    public static int StructVectorDimensions(int x, int y)
    {
        var cells = new Parcel[x & 3];
        if (cells.GetLowerBound(0) != 0 || cells.GetUpperBound(0) != cells.Length - 1) return -1;
        return (int)cells.GetLongLength(0) * 5 + (int)cells.LongLength * 11 + cells.Rank + y;
    }

    private static void CopyPacked(System.Collections.BitArray source, System.Array target) =>
        source.CopyTo(target, 0);

    public static int ErasedBitDestination(int x, int y)
    {
        var scratch = new bool[4];
        scratch[1] = true;
        var bits = new System.Collections.BitArray(2, true);
        var words = new int[1];
        System.Array target;
        if (x < 0) target = Pair(x, y);
        else if (x == 0) target = SeedGrid(x, y);
        else if (x == 7) target = Bounded(-2, 2, 1, 2);
        else target = words;
        CopyPacked(bits, target);
        return words[0] + (scratch[0] ? 41 : 0) + (scratch[1] ? 13 : 0) + y;
    }

    public static int ErasedStorageIdentity(int x, int y)
    {
        System.Array first = new Payload[1, 1];
        System.Array second = new int[1, 1];
        if (first == second || second == first || object.ReferenceEquals(first, second)) return -1;
        if (first is int[,] || second is Payload[,] || first is int[] || second is Payload[]) return -2;
        var copy = CloneCells(first);
        var grid = (Payload[,])copy;
        grid[0, 0] = Make(x, y);
        return Score(grid[0, 0]) + 3 * Empty(((Payload[,])first)[0, 0]);
    }

    private static ref Payload BorrowGrid(Payload[,] cells, int row, int column) =>
        ref cells[row, column];

    private static ref Payload ForwardPayload(ref Payload value) => ref value;

    private static void RewriteName(ref string value, Payload source) => value = source.Name;

    private static void RewriteValues(ref int[] value, Payload source) => value = source.Values;

    private static void RewriteOwner(ref Owner value, Payload source) => value = source.Owner;

    private static int SetNameAt(ref string value, int x)
    {
        value = x < 0 ? "low" : "higher";
        return value.Length * 3 + x;
    }

    public static int GridNameAddress(int x, int y)
    {
        Payload[,] cells = y < 0 ? null : BoundedGrid(-1, 3, 1, 2);
        return SetNameAt(ref cells[x, y].Name, x);
    }

    public static int GridReassign(int x, int y)
    {
        var cells = SingleGrid(x, y);
        ref Payload held = ref ForwardPayload(ref BorrowGrid(cells, -5, 7));
        ref string label = ref held.Name;
        ref Owner owner = ref held.Owner;
        ref int[] values = ref held.Values;
        var saved = held;
        cells[-5, 7] = Make(y, x);
        System.GC.Collect();
        int before = label.Length + owner.Code * 3 + values[1] * 7;
        label = x == y ? "shared" : "distinct";
        owner = saved.Owner;
        values = saved.Values;
        owner.Code = y - 17;
        values[0] = ~x;
        return before + Score(held) * 13 + Score(saved) * 19;
    }

    public static int GridFieldTypes(int x, int y)
    {
        var cells = SingleGrid(x, y);
        var other = Make(y, x);
        RewriteName(ref cells[-5, 7].Name, other);
        RewriteValues(ref cells[-5, 7].Values, other);
        RewriteOwner(ref cells[-5, 7].Owner, other);
        System.GC.Collect();
        other.Owner.Code = x * 7;
        return Score(cells[-5, 7]) + Score(other) * 11;
    }

    private static int UpdateFields(ref string name, ref int[] values, ref Owner owner, Payload donor)
    {
        var previous = values;
        name = donor.Name;
        values = donor.Values;
        RewriteOwner(ref owner, donor);
        System.GC.Collect();
        owner.Code += values[0] * 17;
        return name.Length + previous[1] + values[1] * 31;
    }

    public static int NestedGridFields(int x, int y)
    {
        var parcels = new Parcel[2, 2, 2];
        parcels[1, 0, 1].Item = Make(x, y);
        ref Payload held = ref parcels[1, 0, 1].Item;
        var copy = held;
        int status = UpdateFields(ref held.Name, ref held.Values, ref held.Owner, Make(~x, y));
        return status + Score(copy) * 5 + Score(parcels[1, 0, 1].Item) * 13;
    }

    private static int MoveOwner(in Owner source, ref Owner slot, out Owner saved)
    {
        saved = slot;
        slot = source;
        System.GC.Collect();
        return saved.Code * 5 + slot.Code * 7 + source.Code;
    }

    public static int GridOwnerAlias(int x, int y)
    {
        var cells = BoundedGrid(-5, 2, 7, 3);
        AssignFirst(ref cells[-5, 7].Owner, x * 7 - y);
        AssignFirst(ref cells[-4, 8].Owner, ~y * 7 - x);
        ref Owner source = ref (x < y ? ref cells[-5, 7].Owner : ref cells[-4, 8].Owner);
        int status = MoveOwner(in source, ref cells[-5, 7].Owner, out cells[-5, 8].Owner);
        cells[-5, 7].Owner.Code += 23;
        return status + cells[-5, 8].Owner.Code * 7 + source.Code * 13;
    }

    private static int ReadNames(in string first, in string second) => first.Length * 31 + second.Length;

    private static void ExchangeNames(ref string first, ref string second)
    {
        string tmp = first;
        first = second;
        System.GC.Collect();
        second = tmp;
    }

    public static int GridTextAlias(int x, int y)
    {
        var cells = BoundedGrid(-5, 2, 7, 3);
        cells[-5, 7].Name = x < y ? "first" : "alternate";
        cells[-4, 8].Name = "last";
        ref string first = ref cells[-5, 7].Name;
        ref string second = ref (x == y ? ref first : ref cells[-4, 8].Name);
        int before = ReadNames(in first, in second);
        ExchangeNames(ref first, ref second);
        return before * 17 + ReadNames(in cells[-5, 7].Name, in cells[-4, 8].Name);
    }

    private static void ReplaceVector(out int[] slot, int x, int y)
    {
        slot = new int[2];
        slot[0] = x;
        slot[1] = y;
    }

    private static void RelayVector(out int[] slot, int x, int y) => ReplaceVector(out slot, x, y);

    public static int GridOutVector(int x, int y)
    {
        var cells = SingleGrid(x, y);
        var old = cells[-5, 7];
        RelayVector(out cells[-5, 7].Values, y, x);
        System.GC.Collect();
        old.Values[0] = ~old.Values[0];
        return Score(cells[-5, 7]) + Score(old) * 7;
    }

    private static ref Payload NewBorrow(int x, int y)
    {
        var grid = BoundedGrid(int.MinValue, 2, -7, 3);
        grid[int.MinValue + 1, -5] = Make(x, y);
        return ref ForwardPayload(ref grid[int.MinValue + 1, -5]);
    }

    public static int GridBorrowRoot(int x, int y)
    {
        ref Payload held = ref NewBorrow(x, y);
        ref Owner owner = ref held.Owner;
        ref string name = ref held.Name;
        ref int[] values = ref held.Values;
        System.GC.Collect();
        var copy = held;
        held = Make(y, x);
        int flag = UpdateFields(ref name, ref values, ref owner, copy);
        return flag + Score(held) * 5 + Score(copy);
    }

    private static int CrossClear(System.Array grid, ref int[] values, ref Owner owner, ref string name)
    {
        System.Array.Clear(grid, -5, 1);
        System.GC.Collect();
        if (owner != null || values != null || name != null) return -1;
        var cells = RestoreGrid(grid);
        System.Array.Copy(grid, -1, grid, -5, 1);
        int observed = name.Length + values[1] * 31 + owner.Code * 13;
        values = null;
        owner = null;
        name = null;
        return observed + Empty(cells[-5, 7]) * 19;
    }

    public static int GridAliasClear(int x, int y)
    {
        var cells = RestoreGrid(SeedGrid(x, y));
        int flag = CrossClear(cells, ref cells[-5, 7].Values, ref cells[-5, 7].Owner, ref cells[-5, 7].Name);
        return flag * 3 + Score(cells[-4, 8]) + Empty(cells[-5, 7]);
    }

    public static int GridFieldChoice(int x, int y)
    {
        var cells = SingleGrid(x, y);
        var items = new Payload[2];
        items[1] = Make(y, ~x);
        ref int[] slot = ref (x < 0 ? ref items[1].Values : ref cells[-5, 7].Values);
        Payload donor = default;
        donor.Values = new[] { ~y, x + 3 };
        RewriteValues(ref slot, donor);
        System.GC.Collect();
        return Score(items[1]) + Score(cells[-5, 7]) * 11;
    }

    public static int GridScalarWriteback(int x, int y)
    {
        var cells = RestoreGrid(SeedGrid(x, y));
        ref Payload held = ref BorrowGrid(cells, -5, 7);
        MutateCells(ref held.Tag, ref cells[-4, 8].Tag, y);
        ReplaceWide(ref held.Stamp, Pack(y, x), out cells[-4, 8].Stamp);
        return Score(held) * 17 + Score(cells[-4, 8]);
    }

    private static void AssignFirst(ref Owner slot, int code)
    {
        slot = new Owner();
        slot.Code = code;
    }

    private static void AssignSecond(ref TwinOwner slot, int code)
    {
        slot = new TwinOwner();
        slot.Code = code;
    }

    public static int GridFieldClasses(int x, int y)
    {
        var pairs = new CellPair[2, 3];
        AssignFirst(ref pairs[1, 2].First, x);
        AssignSecond(ref pairs[1, 2].Second, y);
        System.GC.Collect();
        return pairs[1, 2].First.Code * 31 + pairs[1, 2].Second.Code;
    }

    public static int GridAcrossOwners(int x, int y)
    {
        var cells = BoundedGrid(-5, 2, 7, 3);
        AssignFirst(ref cells[-5, 7].Owner, x * 7 - y);
        var pairs = new CellPair[1, 1];
        AssignFirst(ref pairs[0, 0].First, y * 7 - x);
        ref Owner held = ref (x < y ? ref pairs[0, 0].First : ref cells[-5, 7].Owner);
        AssignFirst(ref held, x + y);
        System.GC.Collect();
        return held.Code * 3 + cells[-5, 7].Owner.Code * 5 + pairs[0, 0].First.Code * 7;
    }

    public static int GridSoleFieldRoot(int x, int y)
    {
        ref Owner held = ref NewBorrow(x, y).Owner;
        System.GC.Collect();
        int previous = held.Code;
        AssignFirst(ref held, x ^ ~y);
        System.GC.Collect();
        return previous * 7 + held.Code;
    }

    private static void CopyPayload(in Payload source, out Payload target)
    {
        target = source;
        System.GC.Collect();
    }

    private static int ObservePayload(in Payload item) => ReadNames(in item.Name, in item.Name);

    public static int GridValueDirections(int x, int y)
    {
        var cells = SingleGrid(x, y);
        ref Payload target = ref cells[-4, 8];
        ref Owner previous = ref target.Owner;
        CopyPayload(in cells[-5, 7], out target);
        previous.Code += x * 5;
        target.Tag += y;
        return Score(cells[-5, 7]) * 17 + Score(target) + ObservePayload(in target);
    }

    public static int GridFieldCatch(int x, int y)
    {
        var cells = BoundedGrid(-1, 3, 1, 2);
        AssignFirst(ref cells[0, 1].Owner, x * 7 - y);
        ref Owner target = ref cells[0, 1].Owner;
        int status = 0;
        try { AssignFirst(ref cells[x, y].Owner, y); }
        catch (System.IndexOutOfRangeException) { status = 13; }
        System.GC.Collect();
        target.Code += x;
        return status + cells[0, 1].Owner.Code * 17 + target.Code;
    }

    private static Payload[,] SingleGrid(int x, int y)
    {
        var cells = BoundedGrid(-5, 2, 7, 3);
        cells[-5, 7] = Make(x, y);
        return cells;
    }
}

public sealed class TwinOwner
{
    public int Code;
}

[StructLayout(LayoutKind.Sequential)]
public struct CellPair
{
    public Owner First;
    public TwinOwner Second;
}
