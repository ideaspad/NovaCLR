#nullable disable

internal class SnapshotBase
{
    public readonly int Original;
    public int Current;

    public SnapshotBase(int value)
    {
        Original = value;
        Current = value;
    }

    public SnapshotBase Copy() => (SnapshotBase)MemberwiseClone();
    public static SnapshotBase CopyOf(SnapshotBase source) => (SnapshotBase)source.MemberwiseClone();
}

internal sealed class NumericSnapshot : SnapshotBase
{
    public new long Current;
    public float Fraction;
    public double Large;

    public NumericSnapshot(int x) : base(x)
    {
        Current = ((long)x << 32) | (uint)~x;
        Fraction = x < 0 ? -0.5f : 0.25f;
        Large = x + 0.125;
    }
}

internal sealed class ObjectSnapshot : SnapshotBase
{
    public int Extra;
    public object Marker;
    public ObjectSnapshot Peer;
    public int[] Values;

    public ObjectSnapshot(int value) : base(value)
    {
        Extra = ~value;
        Marker = new object();
        Peer = this;
        Values = new int[1];
        Values[0] = value;
    }
}

public static class ObjectCases
{
    public static int NewIdentity(int x)
    {
        object first = new object();
        object second = new object();
        object alias = x < 0 ? first : second;
        return (object.ReferenceEquals(first, second) ? 1 : 0)
             | (object.ReferenceEquals(alias, first) ? 2 : 0)
             | (object.ReferenceEquals(alias, second) ? 4 : 0)
             | (object.ReferenceEquals(null, first) ? 8 : 0);
    }

    public static int Equality(int x)
    {
        object first = new object();
        object other = x == 0 ? null : x > 0 ? first : new object();
        return (object.Equals(first, other) ? 1 : 0)
             | (object.Equals(other, first) ? 2 : 0)
             | (object.Equals(null, other) ? 4 : 0)
             | (first.Equals(other) ? 8 : 0)
             | (first.Equals(first) ? 16 : 0);
    }

    public static int CloneFields(int x)
    {
        var source = new SnapshotBase(x);
        source.Current = x ^ 19;
        var copy = source.Copy();
        if (object.Equals(source, copy) || !copy.Equals(copy)) return 1;
        if (copy.Original != x || copy.Current != source.Current) return 2;
        copy.Current = unchecked(copy.Current + 11);
        if (source.Current != (x ^ 19)) return 3;
        source.Current = 0;
        return copy.Current;
    }

    public static int CloneReferences(int x)
    {
        var source = new ObjectSnapshot(x);
        var copy = (ObjectSnapshot)source.Copy();
        if (!object.ReferenceEquals(source.Marker, copy.Marker)) return 1;
        if (!object.ReferenceEquals(copy.Peer, source)) return 2;
        if (!object.ReferenceEquals(source.Values, copy.Values)) return 3;
        copy.Marker = new object();
        if (object.ReferenceEquals(source.Marker, copy.Marker)) return 4;
        copy.Values[0] ^= 37;
        copy.Peer.Current = unchecked(x + 23);
        if (copy.Current != x || source.Current != unchecked(x + 23)) return 5;
        return source.Values[0];
    }

    public static int CloneInherited(int x)
    {
        SnapshotBase source = new ObjectSnapshot(x);
        var copy = (ObjectSnapshot)source.Copy();
        if (copy.Original != x || copy.Extra != ~x) return 1;
        copy.Extra ^= 53;
        if (((ObjectSnapshot)source).Extra != ~x) return 2;
        source.Current = 0;
        if (copy.Current != x) return 3;
        return copy.Extra;
    }

    public static int CloneHiddenFields(int x)
    {
        var source = new NumericSnapshot(x);
        SnapshotBase parent = source;
        parent.Current = x ^ 31;
        var copy = (NumericSnapshot)SnapshotBase.CopyOf(parent);
        if (copy.Current != source.Current || ((SnapshotBase)copy).Current != (x ^ 31)) return 1;
        if (copy.Fraction != source.Fraction || copy.Large != source.Large) return 2;
        source.Current = 0;
        source.Fraction = 0;
        source.Large = 0;
        if (copy.Fraction == 0 || copy.Large == 0) return 3;
        return (int)(copy.Current >> 32) ^ (int)copy.Current ^ ((SnapshotBase)copy).Current;
    }

    public static int CloneNullFields(int x)
    {
        var source = new ObjectSnapshot(x);
        source.Marker = null;
        source.Peer = null;
        var copy = (ObjectSnapshot)source.Copy();
        var next = (ObjectSnapshot)copy.Copy();
        if (object.ReferenceEquals(source, next) || object.ReferenceEquals(copy, next)) return 1;
        copy.Marker = source;
        copy.Peer = next;
        if (next.Marker != null || next.Peer != null) return 2;
        next.Values[0] ^= 79;
        if (copy.Values[0] != source.Values[0]) return 3;
        return source.Values[0];
    }

    public static int CloneNullReceiver(int x)
    {
        try
        {
            return SnapshotBase.CopyOf(null).Current;
        }
        catch (System.NullReferenceException)
        {
            return x ^ 103;
        }
    }

    public static int BoxedEquality(int x)
    {
        object first = x;
        object second = x;
        object other = (uint)x;
        return (object.ReferenceEquals(first, second) ? 1 : 0)
             | (object.Equals(first, second) ? 2 : 0)
             | (object.Equals(first, other) ? 4 : 0)
             | (first.Equals(second) ? 8 : 0)
             | (first.Equals(unchecked(x + 1)) ? 16 : 0);
    }

    public static int RuntimeTypeIdentity(int x)
    {
        SnapshotBase first = new ObjectSnapshot(x);
        SnapshotBase second = x < 0 ? new SnapshotBase(x) : new ObjectSnapshot(~x);
        return ((object)first.GetType() == (object)second.GetType() ? 1 : 0)
             | ((object)first.GetType() == (object)first.Copy().GetType() ? 2 : 0)
             | ((object)first.GetType() == (object)new object().GetType() ? 4 : 0)
             | ((object)new object().GetType() == (object)new object().GetType() ? 8 : 0);
    }

    public static int BoxedRuntimeType(int x)
    {
        object signed = x;
        object other = ~x;
        object unsigned = (uint)x;
        return ((object)signed.GetType() == (object)System.TypedReference.GetTargetType(__makeref(x)) ? 1 : 0)
             | ((object)signed.GetType() == (object)other.GetType() ? 2 : 0)
             | ((object)signed.GetType() == (object)unsigned.GetType() ? 4 : 0);
    }

    public static int RuntimeTypeNull(int x)
    {
        object target = x < 0 ? null : new object();
        try
        {
            return target.GetType() is null ? 0 : 7;
        }
        catch (System.NullReferenceException)
        {
            return 13;
        }
    }
}
