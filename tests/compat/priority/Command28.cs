using System;
using System.ComponentModel.Design;
public static class Command28Cases
{
    public static int DefaultId(int x)
    {
        CommandID cmd = default;
        try { return cmd.ID; } catch(NullReferenceException) { return x ^ 73; }
    }
    public static int DefaultGuid(int x)
    {
        CommandID cmd = default;
        try { return cmd.Guid.GetHashCode(); } catch(NullReferenceException) { return x ^ 95; }
    }
    public static int MaybeNull(int x)
    {
        CommandID cmd = x >= 0 ? StandardCommands.Copy : null;
        try { return cmd.ID; } catch(NullReferenceException) { return x ^ 19; }
    }
    public static int DefaultGroup(int x)
    {
        CommandID a = new CommandID(default, x);
        return a.Guid == Guid.Empty ? a.ID : 777;
    }
    public static int Group(int x)
    {
        var a = StandardCommands.Copy;
        var b = StandardCommands.Undo;
        var c = StandardCommands.ArrangeIcons;
        return a.Guid == b.Guid && a.Guid != c.Guid && a.ID != b.ID && b != c ? x^c.ID : 95;
    }
    public static int NewIdentities(int x)
    {
        var a = new CommandID(StandardCommands.Cut.Guid,x);
        var b = new CommandID(StandardCommands.Cut.Guid,x);
        var c = x > 0 ? a : b;
        return a != b && a.ID == b.ID && a.Guid == b.Guid && ((c==a)==(x>0)) ? x^89 : 19;
    }
    public static int FieldIdentities(int x)
    {
        var a = StandardCommands.Copy;
        var b = new CommandID(a.Guid,a.ID);
        return a != b && a == StandardCommands.Copy && b != StandardCommands.Copy ? x^b.ID : 19;
    }
    public static int GroupIdentities(int x)
    {
        var a = new CommandID(StandardCommands.Copy.Guid,x);
        var b = new CommandID(StandardCommands.ArrangeIcons.Guid,x);
        return a != b && a.ID == b.ID && a.Guid != b.Guid ? x^29 : 99;
    }
    public static int ReferenceEquality(int x)
    {
        var a = StandardCommands.Copy;
        var b = new CommandID(a.Guid,a.ID);
        return object.ReferenceEquals(a,StandardCommands.Copy) && !object.ReferenceEquals(a,b) ? x^50 : 992;
    }
    public static int EqualsSame(int x)
    {
        var a = new CommandID(StandardCommands.Copy.Guid,x);
        var b = new CommandID(StandardCommands.Copy.Guid,x);
        return a.Equals(b) ? x ^ 730 : 22;
    }
    public static int EqualsOther(int x)
    {
        var a = new CommandID(StandardCommands.Copy.Guid,x);
        var b = new CommandID(StandardCommands.ArrangeIcons.Guid,x);
        return a.Equals(b) ? 999 : x ^ 95;
    }
    public static int HashCode(int x)
    {
        var a = new CommandID(StandardCommands.Copy.Guid,x);
        var b = new CommandID(StandardCommands.Copy.Guid,x);
        return a.GetHashCode() == b.GetHashCode() ? a.GetHashCode() : 99;
    }
    public static int Text(int x)
    {
        var a = new CommandID(StandardCommands.Copy.Guid,x);
        return a.ToString().Length ^ x;
    }
}
