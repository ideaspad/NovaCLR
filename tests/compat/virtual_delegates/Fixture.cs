using System;

public delegate int Step(int value);
public delegate int Other(int value);
public delegate int OpenStep(Receiver receiver, int value);

public class Receiver
{
    public int Trace;

    public virtual int Apply(int value)
    {
        Trace = 10 * Trace + 1;
        return value + 1;
    }

    public int Divide(int value)
    {
        Trace = 10 * Trace + 3;
        int result = 48 / value;
        Trace = 10 * Trace + 4;
        return result;
    }

    public int Finish(int value)
    {
        Trace = 10 * Trace + 5;
        return value - 7;
    }
}

public sealed class Derived : Receiver
{
    public override int Apply(int value)
    {
        Trace = 10 * Trace + 2;
        return value + 17;
    }
}

public static class ReceiverExtensions
{
    public static int Bound(this Receiver receiver, int value) =>
        receiver == null ? value + 31 : receiver.Apply(value) + 2;

    public static int BoundObject(this object receiver, int value) =>
        receiver == null ? value - 41 : value + 41;
}

public static class Cases
{
    private static Receiver Create(int value) => value < 0 ? new Receiver() : new Derived();
    private static Receiver Maybe(int value) => value == 0 ? null : Create(value);

    public static int Virtual(int value)
    {
        Receiver target = Create(value);
        Step step = target.Apply;
        return step(value) + 100 * target.Trace;
    }

    public static int NullTarget(int value)
    {
        Step step = Maybe(value).Apply;
        return step(value);
    }

    public static int Compare(int value)
    {
        Receiver target = Create(value);
        Step a = target.Apply;
        Step b = target.Apply;
        Step other = Create(value).Apply;
        Step last = target.Finish;
        Other foreign = target.Apply;
        Step empty = a - b;
        return (a == b ? 1 : 0) + (a != other ? 2 : 0) + (a != last ? 4 : 0)
            + (a + last == b + last ? 8 : 0) + (a + last != last + b ? 16 : 0)
            + (a + b != a ? 32 : 0) + ((Delegate)a != (Delegate)foreign ? 64 : 0)
            + (empty == null ? 128 : 0) + (a != b ? 256 : 0) + (a == other ? 512 : 0);
    }

    public static int Remove(int value)
    {
        Receiver target = Create(value);
        Step a = target.Apply;
        Step b = target.Finish;
        Step again = target.Apply;
        Step list = a + b + b + a + b;
        Step trimmed = list - (again + b);
        int result = trimmed(value);
        return result + 100 * target.Trace;
    }

    public static int Catch(int value)
    {
        Receiver target = Create(value);
        Step list = target.Apply;
        list += target.Divide;
        list += target.Finish;
        try
        {
            int result = list(value);
            return 100 * target.Trace + result;
        }
        catch (DivideByZeroException)
        {
            return -target.Trace;
        }
    }

    public static int Propagate(int value)
    {
        Receiver target = Create(value);
        Step list = target.Apply;
        list += target.Divide;
        list += target.Finish;
        return list(value);
    }

    private static Step Capture(int seed) => delta => seed += delta;

    public static int Closure(int value)
    {
        Step first = Capture(value);
        Step second = Capture(value);
        Step list = first + second + first;
        Step reduced = list - first;
        int last = reduced(2);
        return last + 10 * first(3) + 100 * second(4) + (first == second ? 1000 : 0);
    }

    private static int Static(int value) => value - 11;

    public static int Inspect(int value)
    {
        Receiver first = Create(value);
        Receiver second = Create(value);
        Step a = first.Apply;
        Step b = second.Apply;
        Step plain = new Step(Static);
        Step both = a + b;
        Step reduced = both - b;
        return (a.Target == first ? 1 : 0) + (both.Target == second ? 2 : 0)
            + ((both + plain).Target == null ? 4 : 0) + (plain.HasSingleTarget ? 8 : 0)
            + ((a + a).HasSingleTarget ? 16 : 0) + (both.HasSingleTarget ? 32 : 0)
            + (reduced.HasSingleTarget ? 64 : 0) + (reduced.Target == first ? 128 : 0);
    }

    public static int ObjectEquals(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step again = receiver.Apply;
        Step other = Create(value).Apply;
        Other foreign = receiver.Apply;
        return (a.Equals(again) ? 1 : 0) + ((a + other).Equals(again + other) ? 2 : 0)
            + (a.Equals(other) ? 4 : 0) + (a.Equals(foreign) ? 8 : 0)
            + (a.Equals(receiver) ? 16 : 0) + (a.Equals(null) ? 32 : 0)
            + ((other + a).Equals(a + other) ? 64 : 0);
    }

    public static int CaptureTargets(int value)
    {
        int shared = value;
        Step add = n => shared += n;
        Step sub = n => shared -= n;
        Step left = Capture(value);
        Step right = Capture(value);
        int result = (add.Target == sub.Target ? 1 : 0) + (add.Equals(sub) ? 2 : 0)
            + (left.Target == right.Target ? 4 : 0) + (left.Target == null ? 8 : 0)
            + ((left + add).Target == sub.Target ? 16 : 0);
        add(13);
        return result + 100 * sub(5);
    }

    public static int Dynamic(int value)
    {
        Receiver receiver = Create(value);
        Step step = receiver.Apply;
        Step captured = Capture(value);
        Step list = step;
        for (int i = 0; i < (value & 7); ++i)
        {
            if ((i & 1) == 0) list += captured;
            else list += step;
        }
        if (value < 0) list -= captured;
        int result = list(3);
        return result + 10 * receiver.Trace + 10000 * (list.HasSingleTarget ? 1 : 0)
            + 100000 * (list.Target == receiver ? 1 : 0);
    }

    public static int Empty(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step empty = a - a;
        if (value < 0) return empty.HasSingleTarget ? 1 : 0;
        if (value == 0) return empty.Equals(a) ? 1 : 0;
        return empty.Target == null ? 1 : 0;
    }

    public static int RemoveOverlap(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step b = receiver.Finish;
        Step rebound = receiver.Apply;
        Step list = a + b + a + b + a;
        Step result = (Step)Delegate.RemoveAll(list, rebound + b + rebound);
        return result(value) + 100 * receiver.Trace;
    }

    public static int RemoveCascade(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step b = receiver.Finish;
        Step pattern = a + b;
        Step list = a + a + b + b;
        Step other = Create(value).Apply;
        Step survivor = (Step)Delegate.RemoveAll(list + other + pattern, pattern);
        return (Delegate.RemoveAll(list, pattern) == null ? 1 : 0)
            + ((object)survivor == (object)other ? 2 : 0)
            + ((object)Delegate.RemoveAll(list, other) == (object)list ? 4 : 0)
            + ((object)Delegate.RemoveAll(list, null) == (object)list ? 8 : 0)
            + (Delegate.RemoveAll(null, list) == null ? 16 : 0)
            + (Delegate.RemoveAll(null, null) == null ? 32 : 0);
    }

    public static int RemoveRepeated(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step b = receiver.Finish;
        Step block = a;
        for (int i = 0; i < 8 + (value & 3); ++i) block += block;
        Step result = (Step)Delegate.RemoveAll(b + block + b, a);
        return result(value) + 100 * receiver.Trace;
    }

    public static int RemoveMismatch(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Other foreign = receiver.Apply;
        return Delegate.RemoveAll(a, foreign) == null ? 1 : 0;
    }

    public static int Snapshot(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step b = receiver.Finish;
        Step list = a + b + a;
        Delegate[] first = list.GetInvocationList();
        Delegate[] second = list.GetInvocationList();
        first[0] = null;
        first[1] = a;
        return first.Length + 10 * second.Length + 100 * list.GetInvocationList().Length
            + (first == second ? 1000 : 0) + (first[0] == null ? 2000 : 0)
            + ((object)second[0] == (object)a ? 4000 : 0)
            + ((object)second[1] == (object)b ? 8000 : 0)
            + ((object)second[2] == (object)a ? 16000 : 0);
    }

    public static int SnapshotDispatch(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step b = receiver.Finish;
        Delegate[] items = (a + b + b).GetInvocationList();
        int result = 0;
        for (int i = items.Length - 1; i >= 0; --i)
            result = ((Step)items[i])(value);
        return 100 * receiver.Trace + result;
    }

    public static int ListRecombine(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step b = receiver.Finish;
        Delegate[] items = new Delegate[4];
        items[0] = b;
        items[2] = a + b;
        items[3] = a;
        Step list = (Step)Delegate.Combine(items);
        items[0] = null;
        int result = list(value);
        return result + 100 * receiver.Trace + list.GetInvocationList().Length;
    }

    public static int Cloned(int value)
    {
        Step captured = Capture(value);
        Step copy = (Step)captured.Clone();
        Step list = captured + copy;
        Step other = (Step)list.Clone();
        Delegate[] items = other.GetInvocationList();
        int flags = ((object)copy != (object)captured ? 1 : 0) + (captured == copy ? 2 : 0)
            + (copy.Target == captured.Target ? 4 : 0) + ((object)list != (object)other ? 8 : 0)
            + (other == list ? 16 : 0) + ((object)copy.GetInvocationList()[0] == (object)copy ? 32 : 0)
            + ((object)items[0] == (object)captured ? 64 : 0)
            + ((object)items[1] == (object)copy ? 128 : 0);
        return flags + 1000 * other(3);
    }

    public static int ListBounds(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Step b = receiver.Finish;
        Delegate[] items = (a + b).GetInvocationList();
        return ((Step)items[value])(value);
    }

    public static int ArrayMismatch(int value)
    {
        Receiver receiver = Create(value);
        Step a = receiver.Apply;
        Other foreign = receiver.Apply;
        Delegate[] items = (a + a).GetInvocationList();
        items[1] = foreign;
        return Delegate.Combine(items) == null ? 1 : 0;
    }

    public static int ArrayLengths(int value)
    {
        Step a = Capture(value);
        Delegate[] empty = new Delegate[0];
        Delegate[] items = new Delegate[3];
        int flags = (Delegate.Combine((Delegate[])null) == null ? 1 : 0)
            + (Delegate.Combine(empty) == null ? 2 : 0) + (Delegate.Combine(items) == null ? 4 : 0);
        items[1] = a;
        return flags + ((object)Delegate.Combine(items) == (object)a ? 8 : 0);
    }

    public static int NullSnapshot(int value)
    {
        Step a = Capture(value);
        Step empty = a - a;
        if (value < 0) return empty.GetInvocationList().Length;
        return empty.Clone() == null ? 1 : 0;
    }

    public static int OpenStatic(int value)
    {
        OpenStep open = new OpenStep(ReceiverExtensions.Bound);
        Receiver receiver = Create(value);
        int a = open(receiver, value);
        int b = open(null, 2);
        return a + 100 * b + 10000 * receiver.Trace + (open.Target == null ? 1 : 0);
    }

    public static int ClosedStatic(int value)
    {
        Derived receiver = new Derived();
        Step bound = receiver.Bound;
        Step again = receiver.Bound;
        Step different = new Derived().Bound;
        Step copy = (Step)bound.Clone();
        Step list = bound + different + again;
        Step reduced = list - copy;
        int result = reduced(value);
        return result + 100 * receiver.Trace + (bound.Target == receiver ? 1000 : 0)
            + (bound == again ? 2000 : 0) + (bound == different ? 4000 : 0);
    }

    public static int NullStatic(int value)
    {
        Receiver receiver = null;
        Step empty = receiver.Bound;
        Step dynamicTarget = Maybe(value).Bound;
        Step list = empty + dynamicTarget;
        Step saved = (Step)list.GetInvocationList()[0];
        return saved(3) + 100 * list(value) + (saved.Target == null ? 1 : 0)
            + (empty == dynamicTarget ? 2 : 0);
    }

    public static int ObjectStatic(int value)
    {
        Receiver receiver = Maybe(value);
        Step step = receiver.BoundObject;
        return step(value) + (step.Target == receiver ? 100 : 0);
    }

    private static int InspectFrame(Step list, int index)
    {
        Delegate[] local = list.GetInvocationList();
        return ((Step)local[index])(1);
    }

    public static int SnapshotScopes(int value)
    {
        Step step = new Step(Static);
        Step list = step;
        for (int i = 0; i < 12; ++i) list += list;
        Delegate[] outer = step.GetInvocationList();
        int total = 0;
        for (int i = 0; i < 160; ++i)
        {
            try { total += InspectFrame(list, (i & 1) == 0 ? 4095 : 4096); }
            catch (IndexOutOfRangeException) { total += 3; }
        }
        return total + ((Step)outer[0])(value);
    }
}
