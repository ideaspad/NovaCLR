using System;

internal sealed class TypeGapBox<T>
{
}

public static class TypeGapCases
{
    public static int NullableHead(int x)
    {
        Type closed = x < 0 ? typeof(long?) : typeof(uint?);
        Type head = closed.GetGenericTypeDefinition();
        if (head != typeof(Nullable<>) || head == closed) return -1;
        if (typeof(char?).GetGenericTypeDefinition() != head) return -2;
        if (head.GetGenericTypeDefinition() != head || !head.IsGenericTypeDefinition) return -3;
        return x ^ 701;
    }

    public static int LocalHead(int x)
    {
        Type a = typeof(TypeGapBox<int>);
        Type b = typeof(TypeGapBox<long>);
        Type head = a.GetGenericTypeDefinition();
        if (a == b || head == a || head == b) return -1;
        if (head != b.GetGenericTypeDefinition() || head == typeof(Nullable<>)) return -2;
        if (!head.IsGenericTypeDefinition || head.GetGenericTypeDefinition() != head) return -3;
        return x ^ 709;
    }

    public static int NonGenericHead(int x)
    {
        Type plain = x < 0 ? typeof(int) : typeof(long[,]);
        try
        {
            return plain.GetGenericTypeDefinition() == null ? -1 : -2;
        }
        catch (InvalidOperationException)
        {
            return typeof(int?).GetGenericTypeDefinition() == typeof(Nullable<>) ? x ^ 719 : -3;
        }
    }

    public static int RepeatedHead(int x)
    {
        Type value = typeof(bool?);
        Type head = value.GetGenericTypeDefinition();
        for (int i = 0; i < 4; ++i)
        {
            if (value.GetGenericTypeDefinition() != head) return -1;
            if (typeof(short?).GetGenericTypeDefinition() != head) return -2;
            x = unchecked(x * 5 + i);
        }
        return x;
    }

    public static int BoxedNullable(int x)
    {
        long? none = null;
        long? present = x;
        Type wide = typeof(long?);
        if (wide.IsInstanceOfType(none) || !wide.IsInstanceOfType(present)) return -1;
        if (wide.IsInstanceOfType(x) || typeof(ulong?).IsInstanceOfType(present)) return -2;
        if (!typeof(long).IsInstanceOfType(present) || typeof(int?).IsInstanceOfType(null)) return -3;
        return x ^ 727;
    }

    public static int NullableStorage(int x)
    {
        Type code = typeof(char?);
        if (!code.IsInstanceOfType(unchecked((char)x)) || code.IsInstanceOfType(unchecked((ushort)x))) return -1;
        if (!typeof(byte?).IsInstanceOfType(unchecked((byte)x)) ||
            typeof(sbyte?).IsInstanceOfType(unchecked((byte)x))) return -2;
        if (!typeof(bool?).IsInstanceOfType(x != 0) || typeof(bool?).IsInstanceOfType(x)) return -3;
        return x ^ 733;
    }

    public static int MatrixIdentity(int x)
    {
        long[,] matrix = new long[1, 2];
        matrix[0, 1] = x;
        if (!typeof(ulong[,]).IsInstanceOfType(matrix) || !typeof(long[,]).IsInstanceOfType(matrix)) return -1;
        if (typeof(int[,]).IsInstanceOfType(matrix) || typeof(long[]).IsInstanceOfType(matrix)) return -2;
        if (typeof(long[,,]).IsInstanceOfType(matrix) || !typeof(Array).IsInstanceOfType(matrix)) return -3;
        return (int)matrix[0, 1] ^ 739;
    }

    public static int VectorVariance(int x)
    {
        string[] words = new string[2];
        object[] objects = new object[2];
        Type wide = typeof(object[]);
        if (!wide.IsInstanceOfType(words) || !wide.IsInstanceOfType(objects)) return -1;
        if (typeof(string[]).IsInstanceOfType(objects) || wide.IsInstanceOfType(new int[2])) return -2;
        if (wide.IsInstanceOfType(null) || typeof(string[,]).IsInstanceOfType(words)) return -3;
        return x ^ 743;
    }

    public static int MissingReceiver(int x)
    {
        Type missing = null;
        try
        {
            return missing.IsInstanceOfType(x) ? -1 : -2;
        }
        catch (NullReferenceException)
        {
            return typeof(int).IsInstanceOfType(x) ? x ^ 751 : -3;
        }
    }

    public static int DefinitionAndValue(int x)
    {
        Type closed = typeof(int?);
        if (!closed.IsInstanceOfType(x) || closed.IsInstanceOfType((long)x)) return -1;
        Type definition = closed.GetGenericTypeDefinition();
        if (definition == closed || definition != typeof(Nullable<>)) return -2;
        if (closed.GetGenericTypeDefinition() != definition || !closed.IsInstanceOfType(x)) return -3;
        return x ^ 757;
    }
}
