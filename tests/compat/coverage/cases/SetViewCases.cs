using System;
using System.Collections.Generic;

public static class SetViewCases
{
    public static int Inherited(int x)
    {
        var values = new HashSet<int> { 5 };
        ISet<int> writes = values;
        ICollection<int> items = writes;
        bool changed = writes.Add(x);
        items.Add(x);
        items.Add(23);
        int result = changed ? 1 : 0;
        if (writes.Contains(x)) result += 2;
        if (items.Contains(23)) result += 4;
        return result + writes.Count * 13 + items.Count * 31;
    }

    public static int SharedCount(int x)
    {
        var values = new HashSet<int> { 0, x, 7 };
        IReadOnlySet<int> view = values;
        IReadOnlyList<int> history = new List<int> { x, 21, 5, x };
        int before = view.Count;
        values.Remove(7);
        int after = view.Count;
        values.Add(8);
        IReadOnlyCollection<int> size = view;
        return before * 1000 + after * 100 + history.Count * 10 + size.Count;
    }

    public static int EnumeratorVersion(int x)
    {
        var values = new HashSet<int> { x, 3 };
        ISet<int> writes = values;
        var cursor = values.GetEnumerator();
        if (writes.Add(x) || !cursor.MoveNext()) return -2;
        int first = cursor.Current;
        writes.Add(7);
        try
        {
            cursor.MoveNext();
            return -1;
        }
        catch (InvalidOperationException)
        {
            return unchecked(first * 7 + writes.Count * 31 + (writes.Contains(7) ? 1 : 0));
        }
    }

    public static int Recover(int x)
    {
        var values = new HashSet<int> { 13 };
        IReadOnlySet<int> view = null;
        int score = 0;
        for (int attempt = 0; attempt < 2; attempt++)
        {
            try
            {
                if (view.Contains(x)) score += 1;
            }
            catch (NullReferenceException)
            {
                view = values;
                values.Add(x);
                score += view.Count * 7;
            }
        }
        return score;
    }
}
