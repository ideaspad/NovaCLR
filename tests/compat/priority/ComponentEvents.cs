#nullable disable
using System;
using System.ComponentModel;

public static class ComponentEventCases
{
    private sealed class Receiver
    {
        public int Total;

        public void Mark(object sender, HandledEventArgs e)
        {
            Total = unchecked(Total * 5 + (sender == this ? 1 : 2) + (e.Handled ? 2 : 0));
            e.Handled = !e.Handled;
        }

        public void Other(object sender, HandledEventArgs e)
        {
            Total = unchecked(Total * 7 + (e.Handled ? 3 : 4));
        }

        public void Refresh(RefreshEventArgs e)
        {
            Total = unchecked(Total * 11 + (e.ComponentChanged == this ? 1 : 2)
                + (e.TypeChanged == typeof(Receiver) ? 4 : 0));
        }
    }

    public static int Handled(int x)
    {
        var receiver = new Receiver { Total = x };
        var handler = new HandledEventHandler(receiver.Mark);
        var e = new HandledEventArgs(x < 0);
        handler(receiver, e);
        handler(null, e);
        return unchecked(receiver.Total + (e.Handled ? 9 : 0));
    }

    public static int Refresh(int x)
    {
        var receiver = new Receiver { Total = x };
        var handler = new RefreshEventHandler(receiver.Refresh);
        handler(new RefreshEventArgs(receiver));
        handler(new RefreshEventArgs(typeof(Receiver)));
        var empty = new RefreshEventArgs((object)null);
        handler(empty);
        if (empty.ComponentChanged != null || empty.TypeChanged != null) return -1;
        return receiver.Total;
    }

    public static int Asynchronous(int x)
    {
        var receiver = new Receiver();
        var handled = new HandledEventHandler(receiver.Mark);
        var refresh = new RefreshEventHandler(receiver.Refresh);
        var flags = 0;
        try { handled.BeginInvoke(null, new HandledEventArgs(), null, null); }
        catch (PlatformNotSupportedException) { flags |= 1; }
        try { handled.EndInvoke(null); }
        catch (PlatformNotSupportedException) { flags |= 2; }
        try { refresh.BeginInvoke(new RefreshEventArgs(receiver), null, null); }
        catch (PlatformNotSupportedException) { flags |= 4; }
        try { refresh.EndInvoke(null); }
        catch (PlatformNotSupportedException) { flags |= 8; }
        return x ^ flags;
    }

    public static int Ordered(int x)
    {
        var receiver = new Receiver { Total = x };
        var first = new HandledEventHandler(receiver.Mark);
        var second = new HandledEventHandler(receiver.Other);
        var list = new EventHandlerList();
        object key = x;
        object other = x;
        list.AddHandler(key, first);
        list.AddHandler(key, second);
        list.AddHandler(key, first);
        list.RemoveHandler(key, new HandledEventHandler(receiver.Mark));
        list.RemoveHandler(other, second);
        if (list[other] != null) return -1;
        var e = new HandledEventArgs();
        ((HandledEventHandler)list[key])(receiver, e);
        list[key] = second;
        ((HandledEventHandler)list[key])(receiver, e);
        list[key] = null;
        return list[key] == null ? receiver.Total : -2;
    }

    public static int CopyAndReuse(int x)
    {
        var receiver = new Receiver { Total = x };
        var first = new HandledEventHandler(receiver.Mark);
        var second = new HandledEventHandler(receiver.Other);
        var list = new EventHandlerList();
        var source = new EventHandlerList();
        source.AddHandler(null, second);
        source.AddHandler(receiver, first);
        list.AddHandler(null, first);
        list.AddHandlers(source);
        source.Dispose();
        list.AddHandlers(list);
        var e = new HandledEventArgs();
        ((HandledEventHandler)list[null])(null, e);
        ((HandledEventHandler)list[receiver])(receiver, e);
        list.Dispose();
        if (list[null] != null || list[receiver] != null) return -1;
        list.AddHandler(null, first);
        ((HandledEventHandler)list[null])(receiver, e);
        return receiver.Total;
    }

    public static int Incompatible(int x)
    {
        var receiver = new Receiver { Total = x };
        var list = new EventHandlerList();
        list[null] = new HandledEventHandler(receiver.Mark);
        int flags = 0;
        try { list.AddHandler(null, new RefreshEventHandler(receiver.Refresh)); }
        catch (ArgumentException) { flags |= 1; }
        try { list.AddHandlers(null); }
        catch (ArgumentNullException) { flags |= 2; }
        ((HandledEventHandler)list[null])(receiver, new HandledEventArgs());
        return receiver.Total ^ flags;
    }

    public static int Reachability(int x)
    {
        var list = new EventHandlerList();
        list[null] = new HandledEventHandler(new Receiver { Total = x }.Mark);
        GC.Collect();
        var e = new HandledEventArgs();
        ((HandledEventHandler)list[null])(null, e);
        return e.Handled ? x : ~x;
    }
}
