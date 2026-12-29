using System.Runtime.CompilerServices;

public struct Pair
{
    public int X, Y;

    public Pair(int x, int y)
    {
        X = x;
        Y = y;
    }

    public void Shift(int delta)
    {
        X = unchecked(X + delta);
        Y = unchecked(Y - delta);
    }

    public int Score() => unchecked(X * 31 + Y);

    public Pair Combine(Pair snapshot, ref Pair target)
    {
        Shift(3);
        target.Y = unchecked(snapshot.X + X);
        snapshot.X = unchecked(snapshot.Y + target.X);
        return snapshot;
    }
}

public struct Other
{
    public int X, Y;
}

public struct Parcel
{
    public int Tag;
    public Pair First, Second;

    public Parcel(int tag, Pair first, Pair second)
    {
        Tag = tag;
        First = first;
        Second = second;
    }

    public int Score() => unchecked(Tag + 7 * First.Score() + 13 * Second.Score());

    public Pair Replace(Pair next)
    {
        Pair old = First;
        First = next;
        Tag = unchecked(Tag + 1);
        return old;
    }
}

public static class StructCases
{
    public static int Construct(int x) => new Pair(x, 7).X;

    public static int Default(int x)
    {
        Pair empty = default;
        return unchecked(empty.X + empty.Y + x);
    }

    public static int LocalCopy(int x)
    {
        Pair first = new Pair(x, 11);
        Pair copy = first;
        copy.X = 17;
        first.Y = x;
        return unchecked(first.X * 7 + first.Y + copy.X * 11 + copy.Y);
    }

    public static int Instance(int x)
    {
        Pair value = new Pair(x, 9);
        value.Shift(2);
        return value.Score();
    }

    public static int Modify(Pair value)
    {
        value.Shift(3);
        return value.Score();
    }

    public static int ByValue(int x)
    {
        Pair value = new Pair(x, -2);
        int changed = Modify(value);
        return unchecked(changed + 3 * value.Score());
    }

    public static Pair Make(int x) => new Pair(x, unchecked(x + 9));

    public static int Returned(int x)
    {
        Pair value = Make(x);
        return value.Score();
    }

    public static void Update(ref Pair value) => value.Shift(5);

    public static int ByRef(int x)
    {
        Pair value = new Pair(x, 13);
        Update(ref value);
        return value.Score();
    }

    public static int Change(ref Pair first, ref Pair second)
    {
        first.X = unchecked(first.X + 3);
        second.Y = unchecked(second.X * 2);
        return first.Y;
    }

    public static int Alias(int x)
    {
        Pair value = Make(x);
        int result = Change(ref value, ref value);
        return unchecked(result + value.Score());
    }

    public static void Transfer(ref Pair source, ref Pair target)
    {
        target = source;
        source = default;
    }

    public static int WholeCopy(int x)
    {
        Pair first = Make(x);
        Pair second = new Pair(1, 2);
        Transfer(ref first, ref second);
        return unchecked(first.Score() + 3 * second.Score());
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static Pair Unpack(object value) => (Pair)value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsPair(object value) => value is Pair ? 1 : 0;

    public static int BoxRound(int x)
    {
        Pair copy = Unpack(Make(x));
        return copy.Score();
    }

    public static int BoxCopy(int x)
    {
        Pair value = Make(x);
        object boxed = value;
        value.Shift(4);
        Pair copy = Unpack(boxed);
        copy.Shift(7);
        Pair saved = Unpack(boxed);
        return unchecked(value.Score() + 3 * copy.Score() + 5 * saved.Score());
    }

    public static int Identity(int x)
    {
        if (x < 0) return IsPair(new Other { X = x, Y = 1 });
        if (x == 0) return IsPair(null);
        return IsPair(new Pair(x, 1));
    }

    public static int Wrong(int x)
    {
        if (x < 0) return Unpack(new Other { X = x, Y = 1 }).X;
        if (x == 0) return Unpack(null).X;
        return Unpack(new Pair(x, 1)).X;
    }

    public static Parcel Pack(int x) => new Parcel(x, Make(x), new Pair(17, -4));

    public static int NestedCopy(int x)
    {
        Parcel original = Pack(x);
        Parcel copy = original;
        copy.First.Shift(3);
        original.Second.Shift(7);
        return unchecked(original.Score() + 5 * copy.Score());
    }

    public static int SiblingCopy(int x)
    {
        Parcel value = Pack(x);
        value.Second = value.First;
        value.First.Shift(11);
        value.Second.Y = unchecked(value.Second.Y - 5);
        return value.Score();
    }

    public static int NestedReplace(int x)
    {
        Parcel value = Pack(x);
        Pair saved = value.Replace(value.Second);
        value.Second.Shift(7);
        saved.Shift(3);
        return unchecked(value.Score() + 19 * saved.Score());
    }

    public static int NestedTransfer(int x)
    {
        Parcel value = Pack(x);
        Transfer(ref value.First, ref value.Second);
        return value.Score();
    }

    public static int KeepPair(int x)
    {
        Parcel value = Pack(x);
        ref Pair child = ref value.First;
        value = Pack(29);
        child.Shift(x);
        return value.Score();
    }

    public static void Overwrite(ref Parcel value, Parcel next) => value = next;

    public static int KeepInt(int x)
    {
        Parcel value = Pack(x);
        ref int field = ref value.First.Y;
        Overwrite(ref value, Pack(-31));
        field = unchecked(field + x);
        return value.Score();
    }

    public static int ResetAlias(int x)
    {
        Parcel value = Pack(x);
        ref Pair child = ref value.Second;
        value = default;
        child.Shift(x);
        return value.Score();
    }

    public static int MixedAlias(int x)
    {
        Parcel value = Pack(x);
        Pair saved = value.First.Combine(value.First, ref value.First);
        return unchecked(value.Score() + 19 * saved.Score());
    }
}
