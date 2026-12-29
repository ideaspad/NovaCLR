using System;

public static class NestedTypeArgumentCases
{
    public static int NullableIdentity(int x)
    {
        Type[] args = typeof(Tuple<int?, ushort?, bool?>).GetGenericArguments();
        if (args.Length != 3 || args[0] != typeof(int?) || args[1] != typeof(ushort?) || args[2] != typeof(bool?))
            return -1;
        Type slot = args[x & 1];
        Type value = (x & 1) == 0 ? typeof(int) : typeof(ushort);
        if (slot.GetGenericTypeDefinition() != typeof(Nullable<>) || slot.GenericTypeArguments[0] != value) return -2;
        if (Nullable.GetUnderlyingType(slot) != value || Nullable.GetUnderlyingType(args[2]) != typeof(bool)) return -3;
        if (slot == value || slot == args[2]) return -4;
        return x ^ 431;
    }

    public static int NullableInsideArray(int x)
    {
        Type[] args = typeof(Tuple<long?[], long?[,], long?[,,]>).GenericTypeArguments;
        if (args.Length != 3 || args[0] != typeof(long?[]) || args[1] != typeof(long?[,])) return -1;
        if (!args[0].IsSZArray || args[1].IsSZArray || args[1] == args[2]) return -2;
        Type matrix = args[(x & 1) + 1];
        if (!matrix.IsArray || !matrix.IsVariableBoundArray || matrix.GetArrayRank() != 2 + (x & 1)) return -3;
        Type item = matrix.GetElementType();
        if (item != args[0].GetElementType() || item.GetGenericArguments()[0] != typeof(long)) return -4;
        Type[] actual = matrix.GetGenericArguments();
        if (actual.Length != 1 || actual[0] != typeof(long)) return -5;
        if (matrix.GenericTypeArguments.Length != 0) return -6;
        if (Nullable.GetUnderlyingType(matrix) != null) return -7;
        return x ^ 433;
    }

    public static int NestedArrayOwner(int x)
    {
        Type[] args = typeof(Func<Tuple<int, bool?>[], ValueTuple<byte, int?>[,]>).GetGenericArguments();
        if (args[0] != typeof(Tuple<int, bool?>[]) || args[1] != typeof(ValueTuple<byte, int?>[,])) return -1;
        Type child = args[x & 1].GetElementType();
        if (child == null || !child.IsGenericType || args[x & 1].IsGenericType) return -2;
        Type leaf = child.GenericTypeArguments[1];
        if (Nullable.GetUnderlyingType(leaf) != ((x & 1) == 0 ? typeof(bool) : typeof(int))) return -3;
        if (leaf.GetGenericTypeDefinition() != typeof(Nullable<>)) return -4;
        return x ^ 439;
    }
}
