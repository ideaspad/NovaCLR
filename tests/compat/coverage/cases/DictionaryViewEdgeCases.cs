using System;
using System.Collections.Generic;

public static class DictionaryViewEdgeCases
{
    public static int NullKeys(int x)
    {
        try
        {
            return new Dictionary<int, int>.KeyCollection(null).Count;
        }
        catch (ArgumentNullException error)
        {
            return (error.ParamName.Length * 31 + error.Message.Length) ^ x;
        }
    }

    public static int NullValues(int x)
    {
        try
        {
            return new Dictionary<int, int>.ValueCollection(null).Count;
        }
        catch (ArgumentNullException error)
        {
            return (error.Message.Length * 31 + error.ParamName.Length) ^ x;
        }
    }

    public static int DefaultKeys(int x)
    {
        Dictionary<int, int>.KeyCollection.Enumerator cursor = default;
        cursor.Dispose();
        try
        {
            cursor.MoveNext();
            return -211;
        }
        catch (NullReferenceException)
        {
            return cursor.Current ^ x;
        }
    }

    public static int DefaultValues(int x)
    {
        Dictionary<int, int>.ValueCollection.Enumerator cursor = default;
        cursor.Dispose();
        try
        {
            cursor.MoveNext();
            return -212;
        }
        catch (NullReferenceException)
        {
            return cursor.Current ^ ~x;
        }
    }

    public static int Repeat(int x)
    {
        var map = new Dictionary<int, int> { { 7, x }, { 11, x } };
        var keys = map.Keys;
        var values = map.Values;
        var a = keys.GetEnumerator();
        var b = values.GetEnumerator();
        map.EnsureCapacity(127);
        int sum = 0;
        for (int i = 0; i < 2; ++i)
        {
            try
            {
                a.MoveNext();
                return -213;
            }
            catch (InvalidOperationException error)
            {
                sum += error.Message.Length;
            }
            try
            {
                b.MoveNext();
                return -214;
            }
            catch (InvalidOperationException error)
            {
                sum += error.Message.Length;
            }
        }
        int s = x;
        foreach (var value in values)
            s = unchecked(s * 17 + value);
        return s ^ sum;
    }
}
