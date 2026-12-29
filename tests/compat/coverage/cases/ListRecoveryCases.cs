using System;
using System.Collections.Generic;

public static class ListRecoveryCases
{
    public static int MissingRow(int x)
    {
        var rows = new List<int> { x, 8 };
        IList<int> edits = rows;
        try
        {
            edits.RemoveAt(2 + (x & 1));
        }
        catch (ArgumentOutOfRangeException)
        {
            edits.Insert(0, 12);
            return unchecked((edits.IndexOf(x) + 1) * 31 + rows.Count * 7 + rows[1]);
        }
        return rows.Count;
    }
}
