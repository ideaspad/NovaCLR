using System;
using System.Runtime.CompilerServices;

public static class Journal
{
    public static int Starts;
    public static int Count(int x) => Starts;

    public static int Released;
    public static int Divide(int input) => Lifetime(5) / input;
    public static int Drain(int input)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        return Released;
    }

    public static int Lifetime(int input)
    {
        try { return JournalFault<int>.Value; }
        catch (TypeInitializationException failed)
        {
            var data = failed.Data;
            if (input == 1)
            {
                var child = new Exception("child");
                child.Data["watch"] = new JournalWatch { Weight = 10 };
                var parent = new Exception("parent", child);
                parent.Data["self"] = parent;
                parent.Data["watch"] = new JournalWatch { Weight = 1 };
                data["left"] = parent;
                data["right"] = parent;
                return 1;
            }
            if (input == 2)
            {
                var held = (Exception)data["left"];
                data.Remove("left");
                if (data["right"] != held || held.Data["self"] != held) return -1;
                held.InnerException.Data["value"] = 31;
                return 2;
            }
            if (input == 3)
            {
                var held = (Exception)data["right"];
                data.Remove("right");
                GC.Collect();
                data["moved"] = held;
                return held.Data["self"] == held ? 3 : -2;
            }
            if (input == 4)
            {
                var parent = (Exception)data["moved"];
                data["leaf"] = parent.InnerException;
                data.Remove("moved");
                return parent.Data["self"] == parent ? 4 : -3;
            }
            if (input == 5)
            {
                var leaf = (Exception)data["leaf"];
                data.Remove("leaf");
                if (leaf.Message != "child" || ((JournalWatch)leaf.Data["watch"]).Weight != 10) return -4;
                return (int)leaf.Data["value"];
            }
            return data.Count;
        }
    }

    public static int Fork(int input)
    {
        try { return JournalFault<int>.Value; }
        catch (TypeInitializationException failed)
        {
            var data = failed.Data;
            if (input == 1)
            {
                var child = new Exception("shared");
                var graph = new Exception("graph");
                graph.Data["first"] = new Exception("first", child);
                graph.Data["second"] = new Exception("second", child);
                data["bundle"] = graph;
                return 1;
            }
            var bundle = (Exception)data["bundle"];
            if (input == 4)
            {
                if (bundle != null || !data.Contains("bundle")) return -1;
                data.Remove("bundle");
                return data.Count;
            }
            var second = (Exception)bundle.Data["second"];
            if (input == 2)
            {
                var first = (Exception)bundle.Data["first"];
                if (first == second || first.InnerException != second.InnerException) return -2;
                bundle.Data.Remove("first");
                return 2;
            }
            data["bundle"] = null;
            return second.InnerException.Message == "shared" && bundle.Data.Count == 1 ? 3 : -3;
        }
    }

    public static int Drop(int input)
    {
        try { return input > 0 ? JournalFault<int>.Value : JournalFault<long>.Value; }
        catch (TypeInitializationException failed)
        {
            var branch = failed.InnerException;
            var other = (Exception)branch.Data["other"];
            other.Data["watch"] = new JournalWatch { Weight = input > 0 ? 1000 : 100 };
            branch.Data.Remove(branch.InnerException);
            branch.Data.Remove("other");
            return (int)other.Data["number"];
        }
    }

    public static int Survives(int input)
    {
        try { return JournalRelay.Value; }
        catch (TypeInitializationException failed)
        {
            var other = failed.InnerException;
            if (other.Data["self"] != other) return -1;
            return ((JournalWatch)other.Data["watch"]).Weight;
        }
    }

    public static int Record(int input)
    {
        try { return input < 0 ? JournalFault<long>.Value : JournalFault<int>.Value; }
        catch (TypeInitializationException failed)
        {
            var branch = failed.InnerException;
            var root = branch.InnerException;
            var other = (Exception)branch.Data["other"];
            if (root == other || root.Message != other.Message) return -1;
            if (branch.Data["root"] != root || branch.Data[root] != other) return -2;
            if (other.Data["self"] != other || other.Data["branch"] != branch ||
                root.Data["branch"] != branch) return -3;
            if (input == 1 || input == -1)
            {
                failed.Data["self"] = failed;
                root.Data["wrapper"] = failed;
                other.Data["number"] = input;
            }
            if (failed.Data["self"] != failed || root.Data["wrapper"] != failed) return -4;
            return (int)other.Data["number"] + 30;
        }
    }

    public static int Connect(int x)
    {
        try { return JournalFault<int>.Value; }
        catch (TypeInitializationException first)
        {
            try { return JournalFault<long>.Value; }
            catch (TypeInitializationException second)
            {
                if (first == second || first.GetBaseException() == second.GetBaseException()) return -1;
                first.Data["peer"] = second;
                second.Data["peer"] = first;
                return 7;
            }
        }
    }

    public static int Attach(int input)
    {
        try { return JournalFault<int>.Value; }
        catch (TypeInitializationException failed)
        {
            var data = failed.Data;
            if (input == 1)
            {
                var child = new Exception("child");
                var added = new Exception("late", child);
                added.Data["owner"] = failed;
                added.Data["self"] = added;
                child.Data["parent"] = added;
                data["extra"] = added;
                data[added] = child;
            }
            var saved = (Exception)data["extra"];
            if (saved == null) return 0;
            if (saved.Message != "late" || saved.InnerException.Message != "child") return -1;
            if (saved.Data["self"] != saved || saved.Data["owner"] != failed ||
                saved.InnerException.Data["parent"] != saved || data[saved] != saved.InnerException) return -2;
            if (input == 3)
            {
                data.Remove(saved);
                data.Remove("extra");
                return data.Count;
            }
            return 17;
        }
    }

    public static int Relay(int input)
    {
        try { return input == 0 ? JournalFault<int>.Value : JournalRelay.Value; }
        catch (TypeInitializationException first)
        {
            try { return input == 0 ? JournalRelay.Value : JournalFault<int>.Value; }
            catch (TypeInitializationException second)
            {
                var branch = input == 0 ? first.InnerException : second.InnerException;
                var other = input == 0 ? second.InnerException : first.InnerException;
                if (branch.Data["other"] != other || other.Data["branch"] != branch) return -1;
                return other.Data["self"] == other && other != branch.InnerException ? 11 : -2;
            }
        }
    }

    public static int Disconnect(int input)
    {
        try { return input < 0 ? JournalFault<long>.Value : JournalFault<int>.Value; }
        catch (TypeInitializationException failed)
        {
            failed.Data.Remove("peer");
            return failed.Data.Count;
        }
    }

    public static int Follow(int input)
    {
        try { return input < 0 ? JournalFault<long>.Value : JournalFault<int>.Value; }
        catch (TypeInitializationException first)
        {
            var peer = (TypeInitializationException)first.Data["peer"];
            if (peer == null) return 0;
            if (peer == first || peer.Data["peer"] != first || peer.Data["self"] != peer) return -1;
            if (peer.TypeName != first.TypeName || peer.GetBaseException().Data["wrapper"] != peer) return -2;
            var other = (Exception)peer.InnerException.Data["other"];
            return (int)other.Data["number"] + 50;
        }
    }
}

public sealed class JournalWatch
{
    public int Weight;
    ~JournalWatch() => Journal.Released += Weight;
}

public static class JournalFault<T>
{
    public static int Value = 0;
    static JournalFault()
    {
        ++Journal.Starts;
        var root = new Exception("same");
        var other = new Exception("same");
        var branch = new InvalidOperationException("branch", root);
        branch.Data["root"] = root;
        branch.Data["other"] = other;
        branch.Data[root] = other;
        root.Data["branch"] = branch;
        other.Data["self"] = other;
        other.Data["branch"] = branch;
        throw branch;
    }
}

public static class JournalRelay
{
    public static int Value;
    static JournalRelay()
    {
        try { Value = JournalFault<int>.Value; }
        catch (TypeInitializationException failed)
        {
            throw (Exception)failed.InnerException.Data["other"];
        }
    }
}

public static class MetadataState
{
    public static int Seed;
    public static int Starts;
    public static int Count(int input) => Starts;
    public static int Divide(int input) => Edit(3) / input;

    public static int Leaf(int sign)
    {
        try { return sign < 0 ? LeafFault<long>.Value : LeafFault<int>.Value; }
        catch (TypeInitializationException failed)
        {
            var root = failed.GetBaseException();
            if (failed.Data["alias"] == null || failed.Data["alias"] != root.Data["base"]) return -11;
            if (root.Source != "updated" || root.HelpLink != "Ω🦢") return -12;
            return (int)root.Data["count"];
        }
    }

    public static int Edit(int input)
    {
        Seed = input < 0 ? 200 : 100;
        int op = input < 0 ? -input : input;
        try { return input < 0 ? OuterFault<long>.Value : OuterFault<int>.Value; }
        catch (TypeInitializationException outer)
        {
            var inner = outer.InnerException;
            var root = outer.GetBaseException();
            if (op == 1)
            {
                if (root.Source != "original" || root.HelpLink != "link") return -1;
                if (root.Data.Count != 3 || (string)root.Data[7] != "tag") return -2;
                root.Source = "updated";
                root.HelpLink = "Ω🦢";
                inner.Data["alias"] = root.Data["base"];
                outer.Data["ready"] = "yes";
            }
            if (op == 5)
            {
                if (root.HelpLink != null || inner.Data.Count != 0 || outer.Data.Count != 0 ||
                    root.Data.Contains(7) || root.Data.Count != 2) return -5;
                return (int)root.Data["count"];
            }
            if (root.Source != "updated" || root.HelpLink != "Ω🦢") return -3;
            if ((string)outer.Data["ready"] != "yes" || root.Data["base"] == null ||
                inner.Data["alias"] != root.Data["base"]) return -4;
            int count = (int)root.Data["count"];
            if (op == 3) root.Data["count"] = ++count;
            if (op == 4)
            {
                root.HelpLink = null;
                root.Data.Remove(7);
                inner.Data.Clear();
                outer.Data.Remove("ready");
            }
            return count;
        }
    }
}

public static class OuterFault<T>
{
    public static int Value;
    static OuterFault()
    {
        ++MetadataState.Starts;
        Value = LeafFault<T>.Value;
    }
}

public static class LeafFault<T>
{
    public static int Value = 0;
    static LeafFault()
    {
        ++MetadataState.Starts;
        var cause = new Exception("inner");
        cause.Source = "original";
        cause.HelpLink = "link";
        object shared = MetadataState.Seed;
        cause.Data.Add("base", shared);
        cause.Data["count"] = shared;
        cause.Data[7] = "tag";
        throw new InvalidOperationException("outer", cause);
    }
}

// Internal budget tests call this entry on a fresh image. The final
// property write in Edit can be refused inside the active initializer.
public static class MetadataPressure
{
    public static int Value;
    public static int Read(int x) => Value;
    static MetadataPressure()
    {
        ++MetadataState.Starts;
        Value = MetadataState.Edit(1);
    }
}

public static class Snapshot
{
    public static int Starts;
    public static int Seed;
    public static int Count(int x) => Starts;
    public static int Collect(int x)
    {
        GC.Collect();
        return Starts;
    }

    public static int Range(int select)
    {
        Seed = select == -1 ? -71 : select == 1 ? 46 : 92;
        try
        {
            return select < 0 ? RangeFault<int>.Value : RangeFault<long>.Value;
        }
        catch (TypeInitializationException failed)
        {
            var range = (ArgumentOutOfRangeException)failed.InnerException;
            GC.Collect();
            var actual = range.ActualValue;
            if (range.ParamName != "offset" || actual == null) return -1;
            if (actual != range.ActualValue) return -2;
            return (int)actual;
        }
    }

    // This entry does not require a persistent heap or call GC itself.
    public static int Unpinned(int seed)
    {
        Seed = seed;
        try { return RangeFault<char>.Value; }
        catch (TypeInitializationException failed)
        {
            var range = (ArgumentOutOfRangeException)failed.InnerException;
            return range.ActualValue == null ? -1 : (int)range.ActualValue;
        }
    }

    public static int Shared(int select)
    {
        try { return select == 0 ? GroupFault.Value : GroupRelay.Value; }
        catch (TypeInitializationException first)
        {
            try { return select == 0 ? GroupRelay.Value : GroupFault.Value; }
            catch (TypeInitializationException second)
            {
                var group = (AggregateException)(select == 0 ? first.InnerException : second.InnerException);
                var leaf = select == 0 ? second.InnerException : first.InnerException;
                if (group.InnerExceptions.Count != 4) return -1;
                return group.InnerExceptions[3] == leaf && group.InnerExceptions[1] != leaf ? 19 : -2;
            }
        }
    }

    public static object Pin;
    public static int Boxes(int select)
    {
        try { return BoxFault.Value; }
        catch (TypeInitializationException failed)
        {
            var group = (AggregateException)failed.InnerException;
            if (group.InnerExceptions.Count != 4) return -1;
            var first = (ArgumentOutOfRangeException)group.InnerExceptions[0];
            var same = (ArgumentOutOfRangeException)group.InnerExceptions[1];
            var twin = (ArgumentOutOfRangeException)group.InnerExceptions[2];
            var empty = (ArgumentOutOfRangeException)group.InnerExceptions[3];
            if (first.ActualValue == null || first.ActualValue != same.ActualValue ||
                first.ActualValue == twin.ActualValue || empty.ActualValue != null) return -2;
            if (select == 0 && first.ActualValue != Pin) return -3;
            if (select == 1) Pin = null;
            return (int)first.ActualValue + (int)twin.ActualValue;
        }
    }

    public static int Text(int select)
    {
        try { return TextFault.Value; }
        catch (TypeInitializationException failed)
        {
            var range = (ArgumentOutOfRangeException)failed.InnerException;
            if (range.ActualValue == null) return -1;
            return (string)range.ActualValue == "Ω🦢" ? 17 : -2;
        }
    }

    public static int Group(int select)
    {
        try { return GroupFault.Value; }
        catch (TypeInitializationException failed)
        {
            var group = (AggregateException)failed.InnerException;
            if (group.InnerExceptions.Count != 4) return -1;
            var one = (AggregateException)group.InnerExceptions[0];
            var leaf = one.InnerException;
            if (one.InnerExceptions.Count != 1 || one.InnerExceptions[0] != leaf) return -2;
            if (group.InnerException != one || group.InnerExceptions[2] != one) return -3;
            if (one.GetBaseException() != leaf || group.GetBaseException() != group ||
                failed.GetBaseException() != leaf) return -4;
            if (group.InnerExceptions[1] != leaf || group.InnerExceptions[3] == leaf) return -5;
            var flat = group.Flatten();
            if (flat.InnerExceptions.Count != 4 || flat.InnerExceptions[0] != leaf ||
                flat.InnerExceptions[1] != group.InnerExceptions[3] ||
                flat.InnerExceptions[2] != leaf || flat.InnerExceptions[3] != leaf) return -6;
            if (flat.Message != "group (same) (same) (same) (same)") return -7;
            return 41;
        }
    }
}

public static class RangeFault<T>
{
    public static int Value;
    static RangeFault()
    {
        ++Snapshot.Starts;
        Value = Snapshot.Seed;
        throw new ArgumentOutOfRangeException("offset", Value, "bounds");
    }
}

public static class TextFault
{
    public static int Value = 0;
    static TextFault()
    {
        ++Snapshot.Starts;
        throw new ArgumentOutOfRangeException("key", "Ω🦢", "bounds");
    }
}

public static class GroupFault
{
    public static int Value = 0;
    static GroupFault()
    {
        ++Snapshot.Starts;
        var leaf = new Exception("same");
        var one = new AggregateException("one", new Exception[] { leaf });
        throw new AggregateException("group", new Exception[] { one, leaf, one, new Exception("same") });
    }
}

public static class BoxFault
{
    public static int Value = 0;
    static BoxFault()
    {
        ++Snapshot.Starts;
        Snapshot.Pin = 72;
        throw new AggregateException("boxes", new Exception[] {
            new ArgumentOutOfRangeException("a", Snapshot.Pin, "bounds"),
            new ArgumentOutOfRangeException("b", Snapshot.Pin, "bounds"),
            new ArgumentOutOfRangeException("c", 72, "bounds"),
            new ArgumentOutOfRangeException("d", null, "bounds")
        });
    }
}

public static class GroupRelay
{
    public static int Value;
    static GroupRelay()
    {
        ++Snapshot.Starts;
        try { Value = GroupFault.Value; }
        catch (TypeInitializationException failed)
        {
            var group = (AggregateException)failed.InnerException;
            throw group.InnerExceptions[3];
        }
    }
}



public static class Ledger
{
    public static int Runs;
    public static int Failures;
    public static int Zero;
    public static int Attempts;
    public static int AttemptCount(int x) => Attempts;
    public static int Enable(int x) => Zero = x;
    public static int Create(int x) => new Deferred { Number = x }.Number;
    public static int GetDeferred(int x) => Deferred.Value;
    public static int Count(int x) => Runs;
    public static int Failed(int x) => Failures;
    public static int Forward(int x) => Counter.Pure(x);
}

public static class Cycle
{
    public static int Order;
    public static int Denominator;
    public static int ReadOrder(int x) => Order;
    public static int Enable(int x) => Denominator = x;
    public static int Left(int x) => First.Value;
    public static int Right(int x) => Second.Value;

    public static int Starts;
    public static int CountStarts(int x) => Starts;

    public static int Cause(int select)
    {
        try
        {
            if (select == 2) return Fault.Read();
            return select == 0 ? Cases.Outer.Value : Cases.Holder.Inner.Value;
        }
        catch (System.TypeInitializationException error)
        {
            if (error.InnerException == null) return -1;
            var root = error.GetBaseException();
            if (select == 2)
            {
                if (root.Message != "initialization Ω🦢") return -2;
                if (error.InnerException.Message != "wrapper") return -3;
            }
            else if (select == 0 && error.InnerException.InnerException == null) return -4;
            return root.HResult ^ root.Message.Length;
        }
    }

    public static int Pair(int select)
    {
        try
        {
            if (select == 4) return Cases.Sibling.Value;
            if (select == 5) return Cases.Twin.Value;
            return select < 2 ? Cases.Outer.Value : Cases.Holder.Inner.Value;
        }
        catch (System.TypeInitializationException first)
        {
            try
            {
                return (select & 1) == 0 ? Cases.Outer.Read() : Cases.Holder.Inner.Read();
            }
            catch (System.TypeInitializationException second)
            {
                int flags = first == second ? 1 : 0;
                if (first.InnerException == second) flags |= 2;
                if (second.InnerException == first) flags |= 4;
                if (first.GetBaseException() == second.GetBaseException()) flags |= 8;
                return flags;
            }
        }
    }

    public static int Observe(int select)
    {
        try
        {
            return select == 0 ? Cases.Outer.Value : Cases.Holder.Inner.Value;
        }
        catch (System.TypeInitializationException error)
        {
            return error.TypeName == (select == 0 ? "Cases.Outer" : "Inner") ? 17 + select : -1;
        }
    }
}

// Recover reads through three failing initializers. The innermost one sees
// Recover's in-progress write before it throws. Only Recover can complete.
public static class Cascade
{
    public static int Order;
    public static int Seen;
    public static int Divisor;
    public static int Resume(int x) => Recover.Value += x;
    public static int Enable(int x) => Divisor = x;
    public static int Trace(int x) => Order * 100 + Seen;

    public static int Compare(int select)
    {
        try
        {
            if (select == 2) return Bottom.Value;
            if (select == 3) return Relay.Value;
            return Top.Value;
        }
        catch (System.TypeInitializationException first)
        {
            try
            {
                if (select == 1 || select == 3) return Bottom.Read();
                if (select == 4) return Relay.Read();
                return Top.Read();
            }
            catch (System.TypeInitializationException second)
            {
                int flags = first == second ? 1 : 0;
                if (first.InnerException.InnerException == second) flags |= 2;
                if (second.InnerException.InnerException == first) flags |= 4;
                if (first.GetBaseException() == second.GetBaseException()) flags |= 8;
                if (first.InnerException == second.GetBaseException()) flags |= 16;
                if (second.InnerException == first.GetBaseException()) flags |= 32;
                return flags;
            }
        }
    }
}

public static class Recover
{
    public static int Value;
    static Recover()
    {
        Cascade.Order = Cascade.Order * 10 + 1;
        Value = 37;
        try { Value += Top.Value; }
        catch (System.TypeInitializationException error)
        {
            if (error.GetBaseException() is System.DivideByZeroException) Value += 5;
        }
    }
}

public static class Top
{
    public static int Value;
    public static int Read() => Value;
    static Top()
    {
        Cascade.Order = Cascade.Order * 10 + 2;
        Value = Middle.Value;
    }
}

public static class Middle
{
    public static int Value;
    static Middle()
    {
        Cascade.Order = Cascade.Order * 10 + 3;
        Value = Bottom.Value;
    }
}

public static class Bottom
{
    public static int Value;
    public static int Read() => Value;
    static Bottom()
    {
        Cascade.Order = Cascade.Order * 10 + 4;
        Cascade.Seen = Recover.Value;
        Value = Cascade.Seen / Cascade.Divisor;
    }
}

// Rethrow just the original cause so the two cached failures share no
// TypeInitializationException wrapper, even though their roots are identical.
public static class Relay
{
    public static int Value;
    public static int Read() => Value;
    static Relay()
    {
        Cascade.Order = Cascade.Order * 10 + 5;
        try { Value = Bottom.Value; }
        catch (System.TypeInitializationException error) { throw error.InnerException; }
    }
}

public static class Fault
{
    static Fault()
    {
        ++Cycle.Starts;
        if (Cycle.Starts == 1)
            throw new System.InvalidOperationException("wrapper", new System.Exception("initialization Ω🦢"));
    }

    public static int Read() => 33;
}

public static class First
{
    public static int Value;
    static First()
    {
        Cycle.Order = Cycle.Order * 10 + 1;
        Value = 11;
        Value += Second.Value;
    }
}

public static class Second
{
    public static int Value;
    static Second()
    {
        Cycle.Order = Cycle.Order * 10 + 2;
        Value = 23;
        Value += First.Value;
    }
}

namespace Cases
{
    public static class Outer
    {
        public static int Value;
        public static int Read() => Value;
        static Outer()
        {
            Cycle.Order = Cycle.Order * 10 + 3;
            Value = 72;
            Value += Holder.Inner.Value;
        }
    }

    public static class Sibling
    {
        public static int Value;
        static Sibling() => Value = Outer.Value;
    }

    // Matching exception types and messages do not imply a common cause.
    public static class Twin
    {
        public static int Value = 0;
        static Twin() => throw new System.DivideByZeroException();
    }

    public static class Holder
    {
        public static class Inner
        {
            public static int Value;
            public static int Read() => Value;
            static Inner()
            {
                Cycle.Order = Cycle.Order * 10 + 4;
                Value = Outer.Value / Cycle.Denominator;
            }
        }
    }
}

public static class Broken
{
    public static int Value;

    static Broken()
    {
        Ledger.Failures++;
        Value = 1 / Ledger.Zero;
    }

    public static int Read(int x) => Value;
}

// The compiler marks this type BeforeFieldInit. The diagnostic should
// identify the failing field initializer, even when the next access is a store.
public sealed class Deferred
{
    public static int Value = ++Ledger.Attempts / Ledger.Zero;
    public int Number;
    public static int Pure(int x) => x + Ledger.Attempts;
    public static int Read(int x) => Value;
    public static int Set(int x) => Value = x;
}

public sealed class Cell
{
    public int Value;
}

public static class Counter
{
    public static int Value;

    static Counter()
    {
        Ledger.Runs++;
        Value = 41;
    }

    public static int Pure(int x) => unchecked(x + 5);
    public static int Read(int x) => Value;
    public static int Next(int x) => Value++;
    public static int Add(int x) => Value = unchecked(Value + x);

    public static int Divide(int x)
    {
        Value++;
        return Value / x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Change(ref int first, ref int second, int delta)
    {
        first = unchecked(first + delta);
        second = unchecked(second * 3 + 1);
        return first;
    }

    public static int StaticAlias(int x)
    {
        int result = Change(ref Value, ref Value, x);
        return unchecked(result * 17 + Value);
    }

    public static int InstanceAlias(int x)
    {
        Cell cell = x == 0 ? null : new Cell { Value = x };
        int result = Change(ref cell.Value, ref cell.Value, 7);
        return unchecked(result * 17 + cell.Value);
    }
}

public class LazyParent<T>
{
    public static int Stamp = Startup.Mark(1);
    public static int Pure() => Startup.Order;
}

public class EagerChild<T> : LazyParent<T>
{
    public static int StampSeen;
    static EagerChild()
    {
        Startup.Mark(2);
        RuntimeHelpers.RunClassConstructor(typeof(EagerChild<T>).TypeHandle);
        StampSeen = Startup.Mark(3);
    }

    public static int Read() => StampSeen;
}

public class FaultedStart<T>
{
    public static int Value;
    static FaultedStart()
    {
        ++Startup.Starts;
        Value = 64 / Startup.Divisor;
    }
}

public class PairStart<T, U>
{
    public static int Stamp = ++Startup.Pairs;
}

public class InvokeOn<T>
{
    public static void Ensure<U>() =>
        RuntimeHelpers.RunClassConstructor(typeof(PairStart<T, U>).TypeHandle);
}

public class LazyFault<T>
{
    public static int Value = Startup.Compute();
    public static int Pure() => Startup.Attempts;
}

public sealed class Ready<T>
{
    public static int Stamp;

    static Ready()
    {
        Stamp = ++Begin.Total;
    }
}

public sealed class Red { }
public sealed class Blue { }
public class Passive<T> { }

public class Ring<T>
{
    public static int Value;

    static Ring()
    {
        ++Begin.Cycles;
        Value = Begin.Input;
        RuntimeHelpers.RunClassConstructor(typeof(Peer<T>).TypeHandle);
        Value = Peer<T>.Seen + 5;
    }
}

public class Peer<T>
{
    public static int Seen;

    static Peer()
    {
        ++Begin.Cycles;
        RuntimeHelpers.RunClassConstructor(typeof(Ring<T>).TypeHandle);
        Seen = Ring<T>.Value;
    }
}

public static class Begin
{
    public static int Input;
    public static int Total;
    public static int Cycles;

    public static int Cycle(int x)
    {
        Input = x;
        if (x > 0)
        {
            RuntimeHelpers.RunClassConstructor(typeof(Ring<int>).TypeHandle);
            return 100 * Ring<int>.Value + Peer<int>.Seen;
        }
        RuntimeHelpers.RunClassConstructor(typeof(Ring<long>).TypeHandle);
        return 100 * Ring<long>.Value + Peer<long>.Seen;
    }

    private static void Open<T>() =>
        RuntimeHelpers.RunClassConstructor(typeof(Ready<T>).TypeHandle);

    private static void OpenVector<T>() =>
        RuntimeHelpers.RunClassConstructor(typeof(Ready<T[]>).TypeHandle);

    private static void OpenElement<T>() =>
        RuntimeHelpers.RunClassConstructor(typeof(Ready<T>[]).GetElementType().TypeHandle);

    public static int Nominal(int x)
    {
        if (typeof(PairStart<int, long>) == typeof(PairStart<long, int>)) return -1;
        if (typeof(PairStart<int, long>).MetadataToken != typeof(PairStart<long, int>).MetadataToken)
            return -2;
        if (typeof(Ready<Red>).MetadataToken == typeof(PairStart<int, long>).MetadataToken) return -3;
        if (typeof(Ready<Red>).MetadataToken != typeof(Ready<int>).MetadataToken) return -4;
        if (x == 1) OpenVector<int>();
        if (x == 2) OpenElement<uint>();
        if (x == 3) RuntimeHelpers.RunClassConstructor(typeof(Passive<int>).TypeHandle);
        return Total;
    }

    public static int Inspect(int x) =>
        typeof(Ready<int>).MetadataToken == typeof(Ready<uint>).MetadataToken ? Total : -1;

    public static int Indirect(int x)
    {
        if (x == 1)
            RuntimeHelpers.RunClassConstructor(typeof(Ready<byte>[]).GetElementType().TypeHandle);
        if (x == 2)
            RuntimeHelpers.RunClassConstructor(typeof(Ready<byte>[,]).GetElementType().TypeHandle);
        return Total;
    }

    public static int Reflect(int x)
    {
        if (typeof(Ready<int>[]).GetElementType() != typeof(Ready<int>)) return -1;
        if (typeof(Ready<int>) == typeof(Ready<uint>)) return -2;
        if (typeof(Ready<int>).MetadataToken != typeof(Ready<uint>).MetadataToken) return -3;
        if (x == 1) Open<int>();
        if (x == 2) RuntimeHelpers.RunClassConstructor(typeof(Ready<uint>[]).GetElementType().TypeHandle);
        if (x == 3) RuntimeHelpers.RunClassConstructor(typeof(Ready<int>).TypeHandle);
        if (x == 4) Open<uint>();
        return Total;
    }

    public static int Scope(int x)
    {
        if (x == 1) Open<Red>();
        if (x == 2) Open<Blue>();
        if (x == 3) Open<int[]>();
        if (x == 4) RuntimeHelpers.RunClassConstructor(typeof(Ready<Red>).TypeHandle);
        if (x == 5) RuntimeHelpers.RunClassConstructor(typeof(Ready<Blue>).TypeHandle);
        if (x == 6) RuntimeHelpers.RunClassConstructor(typeof(Ready<int[]>).TypeHandle);
        return Total;
    }

    public static int Read(int x)
    {
        if (x == 1) return Ready<int>.Stamp;
        if (x == 2) return Ready<uint>.Stamp;
        if (x == 3) return Ready<Red>.Stamp;
        if (x == 4) return Ready<Blue>.Stamp;
        return Ready<int[]>.Stamp;
    }
}

public static class Startup
{
    public static int Pairs;
    public static int Attempts;
    public static int Denominator;

    public static int Compute()
    {
        ++Attempts;
        return 15 / Denominator;
    }

    public static int Explicit(int input)
    {
        Denominator = input - 1;
        if (input == 0) return LazyFault<int>.Pure();
        try { RuntimeHelpers.RunClassConstructor(typeof(LazyFault<int>).TypeHandle); }
        catch (TypeInitializationException first)
        {
            try { return LazyFault<int>.Value; }
            catch (TypeInitializationException second)
            {
                if (!ReferenceEquals(first, second)) return -1;
                return LazyFault<int>.Pure();
            }
        }
        return -2;
    }

    public static int Schedule(int input)
    {
        if (input == 1) InvokeOn<int>.Ensure<long>();
        else InvokeOn<long>.Ensure<int>();
        return Pairs;
    }

    public static int Stamps(int input) =>
        input == 0 ? PairStart<long, int>.Stamp : PairStart<int, long>.Stamp;
    public static int Order;
    public static int Starts;
    public static int Divisor;

    public static int Mark(int value) => Order = Order * 10 + value;

    public static int Force(int code)
    {
        if (code == 0) return EagerChild<int>.Pure();
        if (code == 1) return EagerChild<int>.Read();
        if (code == 2) return EagerChild<int>.Stamp;
        if (code == 3) RuntimeHelpers.RunClassConstructor(typeof(LazyParent<long>).TypeHandle);
        if (code == 4) RuntimeHelpers.RunClassConstructor(typeof(EagerChild<long>).TypeHandle);
        if (code == 5) return EagerChild<long>.Stamp;
        if (code == 6) return EagerChild<long>.Read();
        return Order;
    }

    public static int ReadStarts(int input) => Starts;

    public static int Recover(int input)
    {
        Divisor = input;
        try { RuntimeHelpers.RunClassConstructor(typeof(FaultedStart<int>).TypeHandle); }
        catch (TypeInitializationException first)
        {
            try { return FaultedStart<int>.Value; }
            catch (TypeInitializationException second)
            {
                if (!ReferenceEquals(first, second)) return -1;
                if (!(first.InnerException is DivideByZeroException)) return -2;
                if (input == 0) return Starts;
                RuntimeHelpers.RunClassConstructor(typeof(FaultedStart<long>).TypeHandle);
                return Starts * 100 + FaultedStart<long>.Value;
            }
        }
        return -3;
    }
}

public static class Envelope<T>
{
    public static int Value;

    static Envelope()
    {
        ++WrappedState.Outer;
        Value = WrappedState.Read<T>() + 1;
    }
}

public static class Signal<T>
{
    public static int Value;

    static Signal()
    {
        ++WrappedState.Inner;
        int seed = WrappedState.Input;
        if (seed == 0)
        {
            Value = 72;
            return;
        }
        if (seed < 0) throw new RuntimeWrappedException(unchecked((uint)seed));
        long bits = ((long)seed << 32) | 0x4205;
        throw new RuntimeWrappedException(bits);
    }
}

public static class Resume<T>
{
    public static int Value;

    static Resume()
    {
        ++WrappedState.Resumed;
        Value = 17;
        try { Value += Envelope<T>.Value; }
        catch (TypeInitializationException error)
        {
            if (error.GetBaseException() is RuntimeWrappedException) Value += 19;
        }
    }
}

public static class WrappedState
{
    public static int Input;
    public static int Outer;
    public static int Inner;
    public static int Exits;
    public static int Caught;
    public static int Resumed;

    public static int Read<T>()
    {
        try { return Signal<T>.Value; }
        catch (TypeInitializationException)
        {
            ++Caught;
            throw;
        }
        finally { ++Exits; }
    }

    public static int Inspect(int input)
    {
        Input = input;
        try
        {
            if (input < 0) RuntimeHelpers.RunClassConstructor(typeof(Envelope<long>).TypeHandle);
            else RuntimeHelpers.RunClassConstructor(typeof(Envelope<int>).TypeHandle);
            return -900;
        }
        catch (TypeInitializationException outer)
        {
            try { return input < 0 ? Read<long>() : Read<int>(); }
            catch (TypeInitializationException inner)
            {
                if (outer.InnerException != inner || inner.InnerException != outer.GetBaseException())
                    return -901;
                if (outer.TypeName != "Envelope`1" || inner.TypeName != "Signal`1") return -902;
                var cause = (RuntimeWrappedException)inner.InnerException;
                if (cause.WrappedException == null) return -903;
                if (input < 0) return unchecked((int)(uint)cause.WrappedException);
                long bits = (long)cause.WrappedException;
                return unchecked((int)(bits >> 32) ^ (int)bits);
            }
        }
    }

    public static int Probe(int value)
    {
        try { return Signal<int>.Value; }
        catch (TypeInitializationException error)
        {
            var wrapped = (RuntimeWrappedException)error.InnerException;
            if (wrapped.WrappedException == null) return -906;
            return (int)((long)wrapped.WrappedException >> 32);
        }
    }

    public static int Pair(int input)
    {
        Input = 0;
        try { return input == 0 ? Envelope<int>.Value : Envelope<long>.Value; }
        catch (TypeInitializationException first)
        {
            try { return input == 0 ? Envelope<long>.Value : Envelope<int>.Value; }
            catch (TypeInitializationException second)
            {
                if (first == second || first.InnerException == second.InnerException ||
                    first.GetBaseException() == second.GetBaseException()) return -904;
                var a = (RuntimeWrappedException)first.GetBaseException();
                var b = (RuntimeWrappedException)second.GetBaseException();
                if (a.WrappedException == null || b.WrappedException == null ||
                    a.WrappedException == b.WrappedException) return -905;
                return Outer * 10 + Inner;
            }
        }
    }

    public static int Recover(int input)
    {
        Input = 0;
        if (input == 0) return Resume<int>.Value;
        if (input == 1) return Resume<long>.Value;
        return Resume<byte>.Value;
    }

    public static int Count(int input) =>
        Outer * 10000 + Inner * 1000 + Caught * 100 + Exits * 10 + Resumed;
}

public sealed class PackageItem
{
    public int Value;
}

public static class StoreFault<T>
{
    public static int Value;

    static StoreFault()
    {
        ++PackageState.Starts;
        if (PackageState.Mode < 0)
        {
            var cells = new int[2];
            cells[0] = PackageState.Mode;
            PackageState.Cells = cells;
            throw new RuntimeWrappedException(cells);
        }
        var item = new PackageItem();
        item.Value = PackageState.Mode;
        PackageState.Item = item;
        throw new RuntimeWrappedException(item);
    }
}

public static class TransferFault<T>
{
    public static int Value;

    static TransferFault()
    {
        ++PackageState.Relays;
        try { Value = StoreFault<T>.Value; }
        catch (TypeInitializationException failed) { throw failed.InnerException; }
    }
}

public static class PackageState
{
    public static int Mode;
    public static int Starts;
    public static int Relays;
    public static PackageItem Item;
    public static int[] Cells;

    public static int Mutate(int value)
    {
        Mode = value;
        try { return value < 0 ? StoreFault<long>.Value : StoreFault<int>.Value; }
        catch (TypeInitializationException first)
        {
            try { return value < 0 ? TransferFault<long>.Value : TransferFault<int>.Value; }
            catch (TypeInitializationException second)
            {
                if (first == second || first.InnerException != second.InnerException) return -910;
                var wrapped = (RuntimeWrappedException)first.InnerException;
                if (wrapped.WrappedException == null) return -911;
                if (value < 0)
                {
                    var cells = (int[])wrapped.WrappedException;
                    if (Cells != null && !ReferenceEquals(Cells, cells)) return -912;
                    Cells = null;
                    cells[1]++;
                    return 100 * cells[0] + cells[1];
                }
                var item = (PackageItem)wrapped.WrappedException;
                if (Item != null && !ReferenceEquals(Item, item)) return -913;
                Item = null;
                return ++item.Value;
            }
        }
    }

    public static int Drain(int value)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        return Starts * 10 + Relays;
    }

    public static int Read(int value)
    {
        GC.Collect();
        try { return value < 0 ? TransferFault<long>.Value : TransferFault<int>.Value; }
        catch (TypeInitializationException error)
        {
            var wrapped = (RuntimeWrappedException)error.InnerException;
            if (wrapped.WrappedException == null) return -914;
            if (value < 0)
            {
                var cells = (int[])wrapped.WrappedException;
                return 100 * cells[0] + cells[1];
            }
            return ((PackageItem)wrapped.WrappedException).Value;
        }
    }
}

public static class ChainFault<T>
{
    public static int Value;
    static ChainFault()
    {
        ++ChainState.Starts;
        var leaf = new Exception("payload");
        var box = new RuntimeWrappedException(leaf);
        leaf.Data["back"] = box;
        throw new AggregateException("chain", new Exception[] { box, leaf, new RuntimeWrappedException(leaf) });
    }
}

public static class ChainState
{
    public static int Late(int action)
    {
        try { return ChainFault<int>.Value; }
        catch (TypeInitializationException error)
        {
            if (action == 1)
            {
                var owner = new Exception("owner");
                owner.Data["drop"] = new RuntimeWrappedException(new Exception("gone"));
                owner.Data["hold"] = new RuntimeWrappedException(new Exception("live"));
                error.Data["owner"] = owner;
                return error.Data.Count;
            }
            var saved = (Exception)error.Data["owner"];
            if (saved == null) return 0;
            if (action == 2)
            {
                saved.Data.Remove("drop");
                return saved.Data.Count;
            }
            if (action == 4)
            {
                error.Data.Remove("owner");
                return error.Data.Count;
            }
            var held = (RuntimeWrappedException)saved.Data["hold"];
            if (held.WrappedException == null) return -923;
            var payload = (Exception)held.WrappedException;
            return payload.Message == "live" && held.GetBaseException() == held ? 71 : -924;
        }
    }

    public static int Graph(int action)
    {
        try { return ChainFault<int>.Value; }
        catch (TypeInitializationException error)
        {
            var group = (AggregateException)error.InnerException;
            var wrapped = (RuntimeWrappedException)group.InnerExceptions[2];
            return wrapped.WrappedException == group.InnerExceptions[1] ? 7 : -925;
        }
    }

    public static int Starts;
    public static int Follow(int value)
    {
        try { return value < 0 ? ChainFault<int>.Value : ChainFault<long>.Value; }
        catch (TypeInitializationException error)
        {
            var group = (AggregateException)error.InnerException;
            var left = (RuntimeWrappedException)group.InnerExceptions[0];
            var middle = group.InnerExceptions[1];
            var right = (RuntimeWrappedException)group.InnerExceptions[2];
            if (left == right || left.WrappedException != middle || right.WrappedException != middle) return -920;
            if (left.InnerException != null || left.GetBaseException() != left) return -921;
            if (middle.Data["back"] != left || middle.Message != "payload") return -922;
            if (value == 1 || value == -1) middle.Data["edge"] = value;
            return (int)middle.Data["edge"] + Starts * 10;
        }
    }
}

public static class Pulse<T>
{
    public static int Value = Start();

    private static int Start()
    {
        ++PulseState.Starts;
        PulseState.Mark(1);
        RuntimeHelpers.RunClassConstructor(typeof(T).TypeHandle);
        PulseState.Mark(4);
        return Value + 5;
    }

    public static int Pure() => PulseState.Starts;
}

public class FirstPulse
{
    public static int Seen;

    static FirstPulse()
    {
        PulseState.Mark(2);
        Pulse<FirstPulse>.Value = 7;
        Seen = Pulse<SecondPulse>.Value;
        PulseState.Mark(3);
    }
}

public class SecondPulse
{
    public static int Seen;

    static SecondPulse()
    {
        PulseState.Mark(5);
        Pulse<SecondPulse>.Value = 17;
        Seen = Pulse<FirstPulse>.Value;
        PulseState.Mark(6);
    }
}

public class BrokenPulse
{
    public static int Value;
    static BrokenPulse()
    {
        ++PulseState.Tries;
        Pulse<BrokenPulse>.Value = 39;
        Value = 42 / PulseState.Divisor;
    }
}

public class GoodPulse
{
    static GoodPulse()
    {
        ++PulseState.Tries;
        Pulse<GoodPulse>.Value = 45;
    }
}

public static class PulseState
{
    public static int Starts;
    public static int Tries;
    public static int Divisor;
    public static int Order;

    public static void Mark(int digit) => Order = Order * 10 + digit;

    public static void Force<T>() => RuntimeHelpers.RunClassConstructor(typeof(T).TypeHandle);

    public static int Begin(int value)
    {
        if (value == 0) return Pulse<FirstPulse>.Pure() * 10 + Pulse<SecondPulse>.Pure();
        if (value == 1) RuntimeHelpers.RunClassConstructor(typeof(Pulse<FirstPulse>).TypeHandle);
        if (value == 2) return Pulse<SecondPulse>.Value;
        return Order;
    }

    public static int Read(int value)
    {
        if (value == 1) Force<FirstPulse>();
        if (value == 2) Force<SecondPulse>();
        if (value == 3) return 100 * FirstPulse.Seen + SecondPulse.Seen;
        if (value == 4) return 100 * Pulse<FirstPulse>.Value + Pulse<SecondPulse>.Value;
        return Order;
    }

    public static int Check(int value)
    {
        Divisor = value;
        try { return Pulse<BrokenPulse>.Value; }
        catch (TypeInitializationException outer)
        {
            try { Force<BrokenPulse>(); }
            catch (TypeInitializationException inner)
            {
                if (outer.TypeName != "Pulse`1" || inner.TypeName != "BrokenPulse") return -931;
                if (outer.InnerException != inner || !(inner.InnerException is DivideByZeroException)) return -932;
                if (outer.GetBaseException() != inner.InnerException) return -933;
                return Starts * 10 + Tries;
            }
            return -934;
        }
    }

    public static int Recover(int value)
    {
        if (value == 1) return Pulse<BrokenPulse>.Pure();
        if (value == 2) return Pulse<GoodPulse>.Value;
        return 100 * Starts + Tries;
    }
}

public class PulseLeaf<T>
{
    public static int Value;
    static PulseLeaf()
    {
        ++PulseNest.Starts;
        Pulse<PulseLeaf<T>>.Value = PulseNest.Seed;
        Value = PulseNest.Seed + 1;
    }
}

public static class PulseNest
{
    public static int Seed;
    public static int Starts;

    public static int Trigger(int value)
    {
        Seed = value;
        if (value < 0) PulseState.Force<PulseLeaf<long>>();
        else PulseState.Force<PulseLeaf<int>>();
        return Starts;
    }

    public static int Observe(int value)
    {
        Seed = value;
        if (value < 0) return Pulse<PulseLeaf<long>>.Value;
        return Pulse<PulseLeaf<int>>.Value;
    }

    public static int Explicit(int value)
    {
        if (value < 0) RuntimeHelpers.RunClassConstructor(typeof(Pulse<PulseLeaf<long>>).TypeHandle);
        else RuntimeHelpers.RunClassConstructor(typeof(Pulse<PulseLeaf<int>>).TypeHandle);
        return PulseState.Starts * 10 + Starts;
    }
}

public static class PulseSwap<T>
{
    public static int Read<U>()
    {
        RuntimeHelpers.RunClassConstructor(typeof(Pulse<PulseLeaf<T>>).TypeHandle);
        RuntimeHelpers.RunClassConstructor(typeof(Pulse<PulseLeaf<U>>).TypeHandle);
        return 100 * Pulse<PulseLeaf<T>>.Value + Pulse<PulseLeaf<U>>.Value;
    }
}

public static class PulsePair
{
    public static int Check(int value) =>
        value == 0 ? PulseSwap<int>.Read<long>() : PulseSwap<long>.Read<int>();
}

public static class ClockArrays
{
    public static int Touch(int value)
    {
        if (value == 0) RuntimeHelpers.RunClassConstructor(typeof(RequiredNode<long>[]).TypeHandle);
        if (value == 1) RuntimeHelpers.RunClassConstructor(typeof(RequiredNode<uint>[,]).TypeHandle);
        if (value == 2) RuntimeHelpers.RunClassConstructor(typeof(DeferredNode<int>[]).TypeHandle);
        if (value == 3) RuntimeHelpers.RunClassConstructor(typeof(DeferredNode<long>[,,]).TypeHandle);
        return ClockState.Count(0);
    }
}

public sealed class DeferredNode<T>
{
    public static int Value = ClockState.Wake<T>();
    public int Item;

    public DeferredNode(int item)
    {
        ++ClockState.Copies;
        Item = item;
    }

    public static int Pure() => ClockState.Wakes;
}

public sealed class RequiredNode<T>
{
    public static int Seen;
    public int Item;

    static RequiredNode()
    {
        ++ClockState.Reads;
        Seen = DeferredNode<T>.Value;
    }

    public RequiredNode(int item)
    {
        ++ClockState.Built;
        Item = item;
    }
}

public static class ClockState
{
    public static int Wakes;
    public static int Reads;
    public static int Copies;
    public static int Built;
    public static int Divisor;

    public static int Wake<T>()
    {
        ++Wakes;
        RuntimeHelpers.RunClassConstructor(typeof(RequiredNode<T>).TypeHandle);
        return 64 / Divisor;
    }

    private static int Bump(ref int x) => ++x;

    public static int Construct(int item)
    {
        var node = item < 0 ? new DeferredNode<long>(item).Item : new DeferredNode<int>(item).Item;
        return 100 * DeferredNode<int>.Pure() + node;
    }

    public static int FieldFirst(int value)
    {
        Divisor = value;
        try { return Bump(ref DeferredNode<int>.Value); }
        catch (TypeInitializationException first)
        {
            try { PulseState.Force<DeferredNode<int>>(); }
            catch (TypeInitializationException again)
            {
                if (first != again || !(first.InnerException is DivideByZeroException)) return -941;
                if (RequiredNode<int>.Seen != 0) return -942;
                return 10 * Wakes + Reads;
            }
            return -943;
        }
    }

    public static int Success(int value)
    {
        Divisor = value;
        var item = new RequiredNode<uint>(value).Item;
        return 100 * RequiredNode<uint>.Seen + item;
    }

    public static int ObjectFirst(int value)
    {
        Divisor = value;
        try { return new RequiredNode<long>(value).Item; }
        catch (TypeInitializationException outer)
        {
            try { return DeferredNode<long>.Value; }
            catch (TypeInitializationException inner)
            {
                if (outer.InnerException != inner || inner.InnerException != outer.GetBaseException()) return -944;
                if (outer.TypeName != "RequiredNode`1" || inner.TypeName != "DeferredNode`1") return -945;
                try { PulseState.Force<RequiredNode<long>>(); }
                catch (TypeInitializationException same)
                {
                    if (same != outer) return -946;
                    return 10 * Wakes + Reads;
                }
            }
            return -947;
        }
    }

    public static int Count(int value) => 1000 * Wakes + 100 * Reads + 10 * Copies + Built;
}

public static class ScopeProbe<T>
{
    public static int Compare<U>()
    {
        int same = typeof(T) == typeof(U) ? 10 : 0;
        return same + (typeof(Pulse<T>) == typeof(Pulse<U>) ? 1 : 0);
    }
}

public static class ScopeCheck
{
    public static int Inspect(int value)
    {
        if (value == 0) return ScopeProbe<FirstPulse>.Compare<FirstPulse>();
        if (value == 1) return ScopeProbe<FirstPulse>.Compare<SecondPulse>();
        if (value == 2) return ScopeProbe<PulseLeaf<int>>.Compare<PulseLeaf<uint>>();
        return ScopeProbe<PulseLeaf<uint>>.Compare<PulseLeaf<uint>>();
    }
}

public static class ArraySlot<T>
{
    public static int Touch<U>()
    {
        RuntimeHelpers.RunClassConstructor(typeof(T[]).TypeHandle);
        RuntimeHelpers.RunClassConstructor(typeof(U[,]).TypeHandle);
        if (typeof(T[]).GetElementType() != typeof(T)) return -951;
        if (typeof(U[,]).GetElementType() != typeof(U)) return -952;
        return ClockState.Count(0);
    }

    public static void Force<U>(int index)
    {
        if (index == 0) RuntimeHelpers.RunClassConstructor(typeof(T[]).GetElementType().TypeHandle);
        else RuntimeHelpers.RunClassConstructor(typeof(U[,,]).GetElementType().TypeHandle);
    }
}

public static class ArrayCross
{
    public static int Touch(int direction)
    {
        if (direction == 0) return ArraySlot<RequiredNode<long>>.Touch<DeferredNode<int>>();
        return ArraySlot<DeferredNode<int>>.Touch<RequiredNode<long>>();
    }

    public static int Observe(int direction)
    {
        try { ArraySlot<RequiredNode<long>>.Force<DeferredNode<int>>(direction); }
        catch (TypeInitializationException first)
        {
            try { return direction == 0 ? RequiredNode<long>.Seen : DeferredNode<int>.Value; }
            catch (TypeInitializationException second)
            {
                if (first != second || !(first.GetBaseException() is DivideByZeroException)) return -953;
                return ClockState.Count(0);
            }
        }
        return -954;
    }
}
