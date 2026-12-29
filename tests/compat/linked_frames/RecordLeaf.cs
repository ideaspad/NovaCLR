using System.Collections.Generic;

namespace Linked;

public enum Identifier : int { One = 1 }

public static class RecordPipe<K, A>
{
    public static KeyValuePair<K, V> Route<B, V>(
        KeyValuePair<K, V> left, KeyValuePair<K, V> right, A first, B second, int flag)
    {
        KeyValuePair<K, V> value;
        if ((flag & 1) != 0) value = left;
        else value = right;
        return RecordEnd<V, A>.Finish<B, K>(value, right, first, second, flag);
    }

    public static KeyValuePair<int, int> Fixed(
        KeyValuePair<int, int> left, KeyValuePair<int, int> right, int flag)
    {
        KeyValuePair<int, int> result;
        if (flag < 0) result = left;
        else result = right;
        return result;
    }
}

public static class RecordEnd<V, A>
{
    public static KeyValuePair<K, V> Finish<B, K>(
        KeyValuePair<K, V> left, KeyValuePair<K, V> right, A first, B second, int flag)
    {
        KeyValuePair<K, V> result;
        if ((flag & 2) == 0) result = left;
        else result = right;
        return result;
    }
}
