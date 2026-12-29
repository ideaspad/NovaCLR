using System.Collections.Generic;

// A queue editor keeps the same list visible through both interfaces.
public static class ListEditorCases
{
    public static int Promote(int x)
    {
        var queue = new List<int> { 91, x, 17 };
        IList<int> pending = queue;
        int index = pending.IndexOf(x);
        pending.RemoveAt(index);
        pending.Insert(0, x);
        return unchecked(queue.Count * 31 + queue[0] * 7 + queue[1] + queue[2]);
    }
}
