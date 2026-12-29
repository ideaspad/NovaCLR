using System;
using System.Collections.Generic;

public static class DictionaryCursorFailureCases
{
    public static int VersionMessage(int x)
    {
        var map = new Dictionary<int, int> { { 17, x } };
        var cursor = map.GetEnumerator();
        map.EnsureCapacity(127);
        try
        {
            cursor.MoveNext();
            return -210;
        }
        catch (InvalidOperationException error)
        {
            var text = error.Message;
            int result = error.HResult ^ x;
            for (int i = 0; i < text.Length; i++)
                result = unchecked(result * 31 + text[i]);
            return result;
        }
    }
}
