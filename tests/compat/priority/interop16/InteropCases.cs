using System;
using System.ComponentModel;
using System.Runtime.CompilerServices;

internal static class Operations
{
    extension(ReadOnlySpan<int> numbers)
    {
        public int Fingerprint
        {
            get
            {
                var current = numbers.GetEnumerator();
                int result = 11;
                while (current.MoveNext())
                    result = unchecked(37 * result + current.Current);
                return result;
            }
        }
    }

    extension(StrongBox<int> box)
    {
        public int Scrambled
        {
            get => box.Value ^ 0x15;
            set => box.Value = unchecked(value * 5 + 17);
        }
    }
}

internal sealed partial class Receiver
{
    public int State { get; set => field = unchecked(value * 3 + 7); }
    public int Calls;
    public partial Receiver(int value);
    public partial event HandledEventHandler Changed;
}

internal sealed partial class Receiver
{
    private readonly EventHandlerList handlers = new EventHandlerList();
    public partial Receiver(int value) => State = value;
    public partial event HandledEventHandler Changed
    {
        add => handlers.AddHandler(this, value);
        remove => handlers.RemoveHandler(this, value);
    }

    public void Notify(int flag)
    {
        var call = (HandledEventHandler)handlers[this];
        call?.Invoke(this, new HandledEventArgs(flag != 0));
    }

    public void First(object sender, HandledEventArgs args)
    {
        GC.Collect();
        Calls++;
        State += (sender == this ? 13 : 29) + (args.Handled ? 1 : 0);
        args.Handled = true;
    }

    public void Second(object sender, HandledEventArgs args)
    {
        Calls++;
        State ^= args.Handled ? 61 : 7;
    }
}

internal sealed class ThinReceiver
{
    public int State { get; set => field = unchecked(value * 3 + 7); }
    public int Calls;
    public void Second(object sender, HandledEventArgs args)
    {
        Calls++;
        State ^= args.Handled ? 61 : 7;
        args.Handled = !args.Handled;
    }

    public void Collect(object sender, HandledEventArgs args)
    {
        GC.Collect();
        First(sender, args);
    }

    public void First(object sender, HandledEventArgs args)
    {
        State = unchecked(State * 13 + (args.Handled ? 5 : 9));
        Calls++;
    }
}

public static class InteropCases
{
    private static int Next(ref int visits) => ++visits;

    public static int ConditionalBox(int x)
    {
        StrongBox<int> box = x < 0 ? null : new StrongBox<int>(x);
        int visits = 0;
        box?.Scrambled += Next(ref visits);
        GC.Collect();
        return (box == null ? x : box.Scrambled) ^ (visits * 97);
    }

    public static int EnumeratorCopy(int x)
    {
        var box = new StrongBox<int>(x);
        var it = new Span<int>(ref box.Value).GetEnumerator();
        if (!it.MoveNext()) return -1;
        var other = it;
        it.Current ^= 25;
        GC.Collect();
        if (other.MoveNext()) return -2;
        other.Current = unchecked(it.Current + 37);
        return box.Scrambled;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Bump(ref int number, int shift)
    {
        GC.Collect();
        number = unchecked(number * 11 + shift);
    }

    public static int AddressOwner(int x)
    {
        var iter = new Span<int>(ref new StrongBox<int>(x).Value).GetEnumerator();
        if (!iter.MoveNext()) return -1;
        Bump(ref iter.Current, 61);
        return iter.Current;
    }

    public static int InvalidAlias(int x)
    {
        var box = new StrongBox<int>(x);
        IStrongBox alias = box;
        var it = new ReadOnlySpan<int>(in box.Value).GetEnumerator();
        if (!it.MoveNext()) return -1;
        try { alias.Value = (short)x; }
        catch (InvalidCastException)
        {
            GC.Collect();
            box.Scrambled = it.Current;
        }
        finally { box.Value ^= 127; }
        return it.Current;
    }

    public static int FoldAfterWrite(int x)
    {
        var box = new StrongBox<int>(x);
        int[] values = new int[5];
        var it = new Span<int>(values, 1, 3).GetEnumerator();
        while (it.MoveNext())
        {
            Bump(ref box.Value, 7);
            it.Current = box.Scrambled;
        }
        return values.Fingerprint;
    }

    public static int StackAndHeap(int x)
    {
        Span<int> data = stackalloc int[3];
        var update = data.GetEnumerator();
        IStrongBox alias = new StrongBox<int>(x);
        while (update.MoveNext())
        {
            update.Current = (int)alias.Value;
            alias.Value = unchecked(update.Current * 17 + 5);
        }
        GC.Collect();
        ReadOnlySpan<int> read = data;
        return read.Fingerprint ^ (int)alias.Value;
    }

    public static int EventOrder(int x)
    {
        var receiver = new ThinReceiver { State = x };
        var events = new EventHandlerList();
        var first = new HandledEventHandler(receiver.First);
        var second = new HandledEventHandler(receiver.Second);
        var seed = new StrongBox<int>(x);
        object key = x;
        events.AddHandler(key, first);
        events.AddHandler(key, second);
        events.AddHandler(key, first);
        events.RemoveHandler(key, first);
        Bump(ref seed.Value, 19);
        var flags = new HandledEventArgs(seed.Scrambled < 0);
        ((HandledEventHandler)events[key])(receiver, flags);
        events.RemoveHandler(key, first);
        ((HandledEventHandler)events[key])(receiver, flags);
        return receiver.State ^ seed.Scrambled ^ (receiver.Calls * 137);
    }

    public static int AliasAfterEvent(int x)
    {
        var receiver = new ThinReceiver { State = x };
        var receiverAlias = receiver;
        var events = new EventHandlerList();
        object key = new object();
        events.AddHandler(key, new HandledEventHandler(receiver.First));
        GC.Collect();
        var flags = new HandledEventArgs(x < 0);
        ((HandledEventHandler)events[key])(receiverAlias, flags);
        events.RemoveHandler(key, new HandledEventHandler(receiverAlias.First));
        if (events[key] != null) return -1;
        return receiver.State ^ receiverAlias.Calls;
    }

    public static int BoxKey(int x)
    {
        var receiver = new ThinReceiver { State = x };
        var list = new EventHandlerList();
        IStrongBox key = new StrongBox<int>(x);
        var handler = new HandledEventHandler(receiver.First);
        list.AddHandler(key, handler);
        IStrongBox other = new StrongBox<int>(x);
        if (list[other] != null) return -2;
        key.Value = ~x;
        GC.Collect();
        ((HandledEventHandler)list[key])(receiver, new HandledEventArgs((int)key.Value < 0));
        list.RemoveHandler(key, handler);
        if (list[key] != null) return -1;
        return receiver.State ^ receiver.Calls;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Mix(int seed, __arglist)
    {
        var it = new ArgIterator(__arglist);
        var box = new StrongBox<int>(seed);
        while (it.GetRemainingCount() != 0)
        {
            int step = __refvalue(it.GetNextArg(), int);
            Bump(ref box.Value, step);
        }
        return box.Scrambled;
    }

    public static int VariableArgs(int x) => Mix(x, __arglist(7, ~x, x));

    public static int Recovery(int x)
    {
        var box = new StrongBox<int>(x);
        var it = new Span<int>(new int[1]).GetEnumerator();
        try { Bump(ref it.Current, box.Value); }
        catch (IndexOutOfRangeException) { box.Scrambled = x; }
        finally { Bump(ref box.Value, 47); }
        if (!it.MoveNext()) return -1;
        it.Current = box.Scrambled;
        return it.Current;
    }
}

public static class InteropBoundaries
{
    public static int EventField(int x)
    {
        var receiver = new Receiver(x);
        var first = new HandledEventHandler(receiver.First);
        var second = new HandledEventHandler(receiver.Second);
        receiver.Changed += first;
        receiver.Changed += second;
        receiver.Changed += first;
        receiver.Changed -= first;
        GC.Collect();
        receiver.Notify(x < 0 ? 1 : 0);
        receiver.Changed -= first;
        receiver.Notify(0);
        receiver.Changed -= second;
        receiver.Notify(1);
        return receiver.State ^ (receiver.Calls * 137);
    }

    public static int CollectionDuringEvent(int x)
    {
        var receiver = new ThinReceiver { State = x };
        var call = new HandledEventHandler(receiver.Collect);
        call(receiver, new HandledEventArgs(x > 0));
        return receiver.State;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Format(bool flag, int value) => flag ? value ^ 17 : ~value;

    public static int BooleanArgument(int x) => Format(x < 0, x);
}
