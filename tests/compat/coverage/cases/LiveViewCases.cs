using System.Collections.Generic;

public static class LiveViewCases
{
    public static int Recent(int x)
    {
        var history = new List<int> { 42, x };
        IReadOnlyList<int> events = history;
        int last = events[events.Count - 1];
        history.Add(27);
        return unchecked(last * 19 + events[events.Count - 1] + events.Count);
    }

    public static int Replace(int x)
    {
        var history = new List<int> { 42, x };
        IList<int> edits = history;
        int i = x & 1;
        edits[i] = unchecked(edits[1 - i] + 1);
        return unchecked(history[0] * 31 + history[1]);
    }
}
