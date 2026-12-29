using System.Collections.Generic;

public static class AccessSetCases
{
    public static int Membership(int x)
    {
        var granted = new HashSet<int> { x, 7 };
        IReadOnlySet<int> permissions = granted;
        return (permissions.Contains(0) ? 1 : 0) + (permissions.Contains(x) ? 2 : 0);
    }

    public static int Grant(int x)
    {
        var granted = new HashSet<int> { 0 };
        ISet<int> permissions = granted;
        bool added = permissions.Add(x);
        bool repeated = permissions.Add(x);
        return (added ? 1 : 0) + (repeated ? 8 : 0) + granted.Count * 2;
    }
}
