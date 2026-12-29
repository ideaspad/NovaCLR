using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;

internal static class Program
{
    private static void Verify(MethodBase method, int offset, byte opcode, FieldInfo field = null)
    {
        var il = method.GetMethodBody().GetILAsByteArray().AsSpan(offset);
        if (il[0] != opcode || (field != null &&
            BinaryPrimitives.ReadInt32LittleEndian(il[1..]) != field.MetadataToken))
            throw new InvalidDataException($"{method} changed at IL_{offset:X4}");
    }

    private static void CheckShape()
    {
        var ensure = typeof(InvokeOn<>).GetMethod(nameof(InvokeOn<int>.Ensure));
        Verify(ensure, 0, 0xd0);
        var token = BinaryPrimitives.ReadInt32LittleEndian(ensure.GetMethodBody().GetILAsByteArray().AsSpan(1));
        if ((token >> 24) != 0x1b ||
            ensure.Module.ResolveType(token, [typeof(int)], [typeof(long)]) != typeof(PairStart<int, long>) ||
            ensure.Module.ResolveType(token, [typeof(long)], [typeof(int)]) != typeof(PairStart<long, int>))
            throw new InvalidDataException("Unexpected two-scope TypeSpec");
        Type counter = typeof(Counter);
        var field = counter.GetField("Value");
        Verify(counter.TypeInitializer, 7, 0x80, typeof(Ledger).GetField("Runs"));
        Verify(counter.TypeInitializer, 14, 0x80, field);
        Verify(counter.GetMethod("Next"), 0, 0x7e, field);
        Verify(counter.GetMethod("Next"), 8, 0x80, field);
        Verify(counter.GetMethod("Divide"), 0x12, 0x5b);
        Verify(typeof(MetadataState).GetMethod("Divide"), 7, 0x5b);
        Verify(typeof(Journal).GetMethod("Divide"), 7, 0x5b);
        Verify(counter.GetMethod("StaticAlias"), 0, 0x7f, field);
        Verify(counter.GetMethod("StaticAlias"), 5, 0x7f, field);
        Verify(counter.GetMethod("InstanceAlias"), 0x14, 0x7c, typeof(Cell).GetField("Value"));
        Verify(counter.GetMethod("InstanceAlias"), 0x1a, 0x7c, typeof(Cell).GetField("Value"));
        Verify(counter.GetMethod("Change"), 2, 0x4a);
        Verify(counter.GetMethod("Change"), 5, 0x54);
        Verify(typeof(Broken).TypeInitializer, 0x12, 0x5b);
        if ((typeof(Deferred).Attributes & TypeAttributes.BeforeFieldInit) == 0 ||
            (typeof(Broken).Attributes & TypeAttributes.BeforeFieldInit) != 0)
            throw new InvalidDataException("Unexpected initialization flags");
        Verify(typeof(Deferred).TypeInitializer, 0x12, 0x5b);
        Verify(typeof(Deferred).GetMethod("Read"), 0, 0x7e, typeof(Deferred).GetField("Value"));
        Verify(typeof(Ledger).GetMethod("GetDeferred"), 0, 0x7e, typeof(Deferred).GetField("Value"));
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        CheckShape();
        bool direct = args[0] == "direct";
        using var output = new StreamWriter(args[0] + ".txt");
        int calls = 0, rows = 0, errors = 0;
        void Invoke(Func<int, int> method, params int[] inputs)
        {
            var values = new int[inputs.Length];
            string exception = "ok", location = "none";
            int failure = -1;
            for (int row = 0; row < inputs.Length; ++row)
            {
                try
                {
                    values[row] = method(inputs[row]);
                    continue;
                }
                catch (DivideByZeroException) when (method.Method.Name == "Divide" && inputs[row] == 0)
                {
                    exception = "System.DivideByZeroException";
                    location = method.Method.DeclaringType == typeof(MetadataState) ||
                               method.Method.DeclaringType == typeof(Journal) ? "IL_0007" : "IL_0012";
                }
                catch (NullReferenceException) when (method.Method.Name == "InstanceAlias" && inputs[row] == 0)
                {
                    exception = "System.NullReferenceException";
                    location = "IL_0014";
                }
                catch (TypeInitializationException e) when (
                    ((e.TypeName == "Broken" && method.Method.DeclaringType == typeof(Broken)) ||
                     (e.TypeName == "Deferred" && method.Method.Name is "Read" or "Set" or "GetDeferred")) &&
                    e.InnerException is DivideByZeroException)
                {
                    exception = "System.TypeInitializationException";
                    location = "IL_0012";
                }
                failure = row;
                ++errors;
                break;
            }
            ++calls;
            rows += inputs.Length;
            output.WriteLine($"{method.Method.DeclaringType.Name} {method.Method.Name} " +
                             $"{inputs.Length} {failure} {exception} {location}");
            for (int i = 0; i < inputs.Length; ++i)
                output.WriteLine($"{inputs[i]} {values[i]}");
        }

        if ((typeof(LazyParent<>).Attributes & TypeAttributes.BeforeFieldInit) == 0 ||
            (typeof(EagerChild<>).Attributes & TypeAttributes.BeforeFieldInit) != 0)
            throw new InvalidDataException("Unexpected generic initialization flags");
        Invoke(Startup.Force, 0);
        if (direct)
        {
            Invoke(Startup.Force, 1, 2, 3, 4);
            Invoke(Startup.Force, 5, 6, 3, 4);
        }
        else
        {
            Invoke(Startup.Force, 4, 5, 2, 1);
            Invoke(Startup.Force, 3, 6, 4, 1);
        }
        Invoke(Startup.Recover, 0, 4, 8);
        Invoke(Startup.Recover, 2, 0, 1);
        Invoke(Startup.Schedule, direct ? 1 : 0, 0, 1, 0);
        Invoke(Startup.Stamps, 0, 1);
        Invoke(Startup.Explicit, 0, 1, 3, 0);
        if (Startup.Pairs != 2 || Startup.Stamps(0) != (direct ? 2 : 1) || Startup.Attempts != 1)
            throw new InvalidDataException("Unexpected handle identity or repeated failure");
        if (Startup.Starts != 2 || Startup.Order != 231123)
            throw new InvalidDataException("Unexpected generic initialization sequence");
        Invoke(Begin.Cycle, direct ? 7 : -8, -9, 3, -2);
        Invoke(Begin.Cycle, 5, -5);
        Invoke(Begin.Inspect, 0);
        Invoke(Begin.Reflect, 0, direct ? 1 : 2, 3, 4);
        Invoke(Begin.Reflect, 1, 2);
        Invoke(Begin.Scope, direct ? 1 : 6, 2, 3, 4);
        Invoke(Begin.Scope, 5, 6, 1);
        Invoke(Begin.Read, 1, 2, 3, 4);
        Invoke(Begin.Read, 5);
        if (Begin.Cycles != 4 || Begin.Total != 5)
            throw new InvalidDataException("Unexpected recursive or aliased initialization");
        Invoke(Begin.Indirect, 0, direct ? 1 : 2, 2, 1);
        Invoke(Begin.Nominal, 0, 1, 2, 3);
        if (Begin.Total != 6) throw new InvalidDataException("Array element did not initialize exactly once");
        Invoke(WrappedState.Inspect, direct ? 37 : -41);
        Invoke(WrappedState.Inspect, direct ? -41 : 37);
        Invoke(WrappedState.Inspect, 13, -12, 8, -4);
        Invoke(WrappedState.Pair, 0, 1);
        Invoke(WrappedState.Recover, 0, 1, 2, 0);
        Invoke(WrappedState.Count, 0);
        if (WrappedState.Outer != 3 || WrappedState.Inner != 3 || WrappedState.Resumed != 3 ||
            WrappedState.Caught != 8 || WrappedState.Exits != 9)
            throw new InvalidDataException("Unexpected generic exception recovery or retry");
        Invoke(WrappedState.Probe, 0, 1);
        Invoke(PackageState.Mutate, direct ? 11 : -12, direct ? -12 : 11);
        Invoke(PackageState.Drain, 0);
        Invoke(PackageState.Read, -1, 1);
        Invoke(PackageState.Mutate, 7, -3);
        Invoke(PackageState.Drain, 0);
        Invoke(PackageState.Read, 1, -1);
        if (PackageState.Starts != 2 || PackageState.Relays != 2 ||
            PackageState.Read(1) != 13 || PackageState.Read(-1) != -1198)
            throw new InvalidDataException("Lost an initializer payload or repeated a constructor");
        Invoke(ChainState.Follow, direct ? -1 : 1, direct ? 1 : -1);
        Invoke(ChainState.Follow, -2, 2, -2, 2);
        if (ChainState.Starts != 2 || ChainState.Follow(3) != 21 || ChainState.Follow(-3) != 19)
            throw new InvalidDataException("Lost a wrapped exception edge or mixed two closed owners");
        Invoke(ChainState.Late, 1, 2, 3);
        Invoke(ChainState.Late, 4, 0);
        Invoke(ScopeCheck.Inspect, 0, 1, 2, 3);
        if (PulseState.Starts != 0 || PulseNest.Starts != 0)
            throw new InvalidDataException("Type inspection ran a class initializer");
        if ((typeof(Pulse<>).Attributes & TypeAttributes.BeforeFieldInit) == 0 ||
            (typeof(FirstPulse).Attributes & TypeAttributes.BeforeFieldInit) != 0)
            throw new InvalidDataException("Unexpected pulse initialization flags");
        Invoke(PulseState.Begin, 0, direct ? 1 : 2, 0);
        Invoke(PulseState.Read, direct ? 2 : 1, 3, 4);
        Invoke(PulseState.Begin, direct ? 2 : 1, 0);
        Invoke(PulseState.Read, 1, 2, 3, 4);
        if (PulseState.Starts != 2 || PulseState.Read(4) != 1222 ||
            PulseState.Read(3) != (direct ? 2207 : 1712))
            throw new InvalidDataException("Lost recursive state or initialized twice");
        Invoke(PulseState.Check, 0, 7);
        Invoke(PulseState.Recover, 1, 2, 1, 0);
        Invoke(PulseState.Check, 9);
        if (PulseState.Starts != 4 || PulseState.Tries != 2 || PulseState.Check(1) != 42)
            throw new InvalidDataException("Lost a closed initializer failure");
        Invoke(PulseNest.Trigger, direct ? 13 : -17);
        Invoke(PulseNest.Observe, direct ? -17 : 13);
        Invoke(PulseNest.Trigger, 1, -1);
        Invoke(PulseNest.Observe, 1, -1);
        Invoke(PulseNest.Explicit, 1, -1);
        if (PulseNest.Starts != 2 || PulseState.Starts != 6)
            throw new InvalidDataException("Lost nested initialization identity");
        Invoke(PulsePair.Check, 0, 1, 0);
        if (PulsePair.Check(0) != (direct ? 1288 : 1783) ||
            PulsePair.Check(1) != (direct ? -1187 : -1682) || PulseState.Starts != 6)
            throw new InvalidDataException("Lost nested generic caller identity");
        Invoke(ArrayCross.Touch, 0, 1);
        Invoke(ClockArrays.Touch, 0, 1, 2, 3);
        if (ClockState.Count(0) != 0)
            throw new InvalidDataException("An array initialized its element type");
        if ((typeof(DeferredNode<>).Attributes & TypeAttributes.BeforeFieldInit) == 0 ||
            (typeof(RequiredNode<>).Attributes & TypeAttributes.BeforeFieldInit) != 0)
            throw new InvalidDataException("Unexpected constructor timing flags");
        Invoke(ClockState.Construct, 5, -7);
        Invoke(ClockState.Count, 0);
        if (direct) Invoke(ClockState.FieldFirst, 0, 4);
        else Invoke(ClockState.ObjectFirst, 0, 4);
        Invoke(ClockState.Construct, -8, 6);
        Invoke(ClockState.Success, 8, 4);
        if (direct) Invoke(ClockState.ObjectFirst, 0, 9);
        else Invoke(ClockState.FieldFirst, 0, 9);
        Invoke(ClockState.Construct, 9, -4);
        Invoke(ClockState.FieldFirst, 1);
        Invoke(ClockState.ObjectFirst, 1);
        Invoke(ClockState.Count, 0);
        if (ClockState.Count(0) != 3362 || RequiredNode<uint>.Seen != 8 ||
            ClockState.FieldFirst(1) != 33 || ClockState.ObjectFirst(1) != 33)
            throw new InvalidDataException("Unexpected constructor retry or beforefieldinit trigger");
        Invoke(ClockArrays.Touch, 3, 2, 1, 0);
        Invoke(ArrayCross.Touch, 1, 0);
        Invoke(ArrayCross.Observe, 0, 1, 0);
        if (ArrayCross.Observe(0) != 3362 || ArrayCross.Observe(1) != 3362)
            throw new InvalidDataException("Lost element failure through scoped array");
        if (ClockState.Count(0) != 3362)
            throw new InvalidDataException("An array observed a cached element failure");
        Invoke(Ledger.Count, 0);
        if (direct) Invoke(Counter.Pure, 3);
        else Invoke(Ledger.Forward, 3);
        Invoke(Ledger.Count, 0);
        if (Ledger.Runs != 1) throw new InvalidDataException("Missing precise initialization");
        Invoke(Counter.Read, 0);
        Invoke(Counter.Next, 0);
        Invoke(Counter.Read, 0);
        Invoke(Counter.Next, 0, 0, 0);
        Invoke(Counter.Next, 0, 0);
        Invoke(Counter.Read, 0);
        Invoke(Counter.Add, int.MaxValue, 1, int.MinValue, -8);
        Invoke(Counter.Read, 0);

        Invoke(Counter.Divide, 0);
        Invoke(Counter.Read, 0);
        Invoke(Counter.Divide, 2, 3, 0, 1);
        Invoke(Counter.Read, 0);
        Invoke(Counter.Divide, 0, 1);
        Invoke(Counter.Read, 0);
        Invoke(Counter.Divide, 2);
        Invoke(Counter.Read, 0);

        Invoke(Counter.StaticAlias, 1, -2, int.MaxValue);
        Invoke(Counter.Read, 0);
        Invoke(Counter.StaticAlias, 0);
        Invoke(Counter.Read, 0);
        Invoke(Counter.InstanceAlias, 5);
        Invoke(Counter.InstanceAlias, -1, int.MinValue, int.MaxValue);
        Invoke(Counter.InstanceAlias, 0);
        Invoke(Counter.InstanceAlias, 6, 0, 99);
        Invoke(Counter.InstanceAlias, 7);
        Invoke(Counter.Read, 0);
        Invoke(Ledger.Forward, 0);
        Invoke(Counter.Pure, 0);
        Invoke(Ledger.Count, 0);

        Invoke(Ledger.Failed, 0);
        Invoke(Broken.Read, 0);
        Invoke(Ledger.Failed, 0);
        Invoke(Broken.Read, 1);
        Invoke(Ledger.Failed, 0);
        if (Ledger.Failures != 1 || Ledger.Runs != 1 || errors != 7)
            throw new InvalidDataException("Unexpected initializer or exception counts");
        Invoke(Deferred.Pure, 6);
        Invoke(Ledger.Create, -8);
        Invoke(Ledger.AttemptCount, 0);
        if (Ledger.Attempts != 0) throw new InvalidDataException("Premature initialization");
        if (direct) Invoke(Deferred.Read, 0);
        else Invoke(Ledger.GetDeferred, 0);
        Invoke(Ledger.AttemptCount, 0);
        Invoke(Ledger.Enable, 1);
        Invoke(Deferred.Pure, -10);
        Invoke(Ledger.Create, 42);
        Invoke(Deferred.Set, 8, 9);
        if (direct) Invoke(Ledger.GetDeferred, 0);
        else Invoke(Deferred.Read, 0);
        Invoke(Ledger.AttemptCount, 0);
        if (Ledger.Attempts != 1 || errors != 10)
            throw new InvalidDataException("Unexpected deferred failure count");
        if (direct) Invoke(Cycle.Left, 0);
        else Invoke(Cycle.Right, 0);
        Invoke(Cycle.Left, 0);
        Invoke(Cycle.Right, 0);
        Invoke(Cycle.ReadOrder, 0);
        if (Cycle.Order != (direct ? 12 : 21) || First.Value != (direct ? 45 : 34) ||
            Second.Value != (direct ? 34 : 57))
            throw new InvalidDataException("Unexpected recursive initialization order");
        Invoke(Cycle.Pair, 0);
        Invoke(Cycle.Observe, 0);
        Invoke(Cycle.ReadOrder, 0);
        Invoke(Cycle.Enable, 2);
        Invoke(Cycle.Observe, 1, 0, 1);
        Invoke(Cycle.ReadOrder, 0);
        if (Cycle.Order != (direct ? 1234 : 2134) || Cycle.Observe(0) != 17 || Cycle.Observe(1) != 18)
            throw new InvalidDataException("Unexpected nested initialization failure");
        Invoke(Cycle.Cause, 0);
        Invoke(Cycle.Cause, 1);
        Invoke(Cycle.Cause, 2);
        Invoke(Cycle.CountStarts, 0);
        Invoke(Cycle.Cause, 2, 1, 0, 2);
        Invoke(Cycle.CountStarts, 0);
        var divide = new DivideByZeroException();
        if (Cycle.Starts != 1 || Cycle.Cause(2) != (new Exception().HResult ^ "initialization Ω🦢".Length) ||
            Cycle.Cause(0) != Cycle.Cause(1) || Cycle.Cause(0) != (divide.HResult ^ divide.Message.Length))
            throw new InvalidDataException("Unexpected cached initialization cause");
        Invoke(Cycle.Pair, 0, 1, 2, 3);
        Invoke(Cycle.Pair, 3, 2, 1, 0);
        Invoke(Cycle.Pair, 4, 5, 4, 5);
        if (Cycle.Pair(0) != 9 || Cycle.Pair(1) != 10 || Cycle.Pair(2) != 12 ||
            Cycle.Pair(3) != 9 || Cycle.Pair(4) != 10 || Cycle.Pair(5) != 0)
            throw new InvalidDataException("Unexpected initialization failure identity");
        Invoke(Cycle.ReadOrder, 0);
        Invoke(Cascade.Resume, 0);
        Invoke(Cascade.Trace, 0);
        if (Recover.Value != 42 || Cascade.Trace(0) != 123437)
            throw new InvalidDataException("Unexpected recursive recovery");
        Invoke(Cascade.Enable, 1);
        Invoke(Cascade.Compare, 0, 1, 2);
        Invoke(Cascade.Compare, direct ? 3 : 4);
        Invoke(Cascade.Compare, 3, 4, 4, 3);
        Invoke(Cascade.Trace, 0);
        Invoke(Cascade.Resume, -2, 3);
        if (Recover.Value != 43 || Cascade.Trace(0) != 1234537 ||
            Cascade.Compare(0) != 9 || Cascade.Compare(1) != 42 || Cascade.Compare(2) != 28 ||
            Cascade.Compare(3) != 56 || Cascade.Compare(4) != 40)
            throw new InvalidDataException("Unexpected recursive failure identity");
        Invoke(Snapshot.Range, direct ? -1 : 1);
        Invoke(Snapshot.Range, direct ? 1 : -1);
        Invoke(Snapshot.Text, 0);
        Invoke(Snapshot.Group, 0);
        Invoke(Snapshot.Unpinned, 31);
        Invoke(Snapshot.Shared, direct ? 0 : 1);
        Invoke(Snapshot.Boxes, 0);
        Invoke(Snapshot.Collect, 0);
        Invoke(Snapshot.Boxes, 0, 1);
        Invoke(Snapshot.Collect, 0);
        Invoke(Snapshot.Boxes, 2);
        Invoke(Snapshot.Range, -2, 2, 1, -1);
        Invoke(Snapshot.Text, 0, 0);
        Invoke(Snapshot.Group, 0, 0);
        Invoke(Snapshot.Unpinned, 99, 42);
        Invoke(Snapshot.Shared, 0, 1, 1, 0);
        Invoke(Snapshot.Count, 0);
        if (Snapshot.Starts != 7 || Snapshot.Boxes(2) != 144 ||
            Snapshot.Unpinned(92) != 31 || Snapshot.Shared(0) != 19 || Snapshot.Shared(1) != 19 ||
            Snapshot.Range(-1) != -71 || Snapshot.Range(1) != 46 ||
            Snapshot.Text(0) != 17 || Snapshot.Group(0) != 41)
            throw new InvalidDataException("Unexpected cached initializer data");
        Invoke(MetadataState.Edit, direct ? 1 : -1);
        Invoke(MetadataState.Edit, direct ? -1 : 1);
        Invoke(MetadataState.Edit, 2, -2, 2, -2);
        Invoke(MetadataState.Divide, 3, 0, 99);
        Invoke(MetadataState.Edit, 2, -2);
        Invoke(Snapshot.Collect, 0);
        Invoke(MetadataState.Leaf, 1, -1);
        if (MetadataState.Leaf(1) != 102 || MetadataState.Leaf(-1) != 200)
            throw new InvalidDataException("Unexpected shared state after batch failure");
        Invoke(MetadataState.Edit, 4, 5, -2);
        Invoke(MetadataState.Edit, -4, -5, 5);
        Invoke(MetadataState.Count, 0);
        if (MetadataState.Starts != 4 || MetadataState.Edit(5) != 102 ||
            MetadataState.Edit(-5) != 200 || errors != 11)
            throw new InvalidDataException("Unexpected mutable failure metadata");
        Invoke(Journal.Record, direct ? 1 : -1);
        Invoke(Journal.Record, direct ? -1 : 1);
        Invoke(Journal.Record, -2, 2, 2, -2);
        Invoke(Journal.Connect, 0);
        Invoke(Snapshot.Collect, 0);
        Invoke(Journal.Follow, 1, -1, -1, 1);
        Invoke(Journal.Record, 2, -2);
        Invoke(Journal.Count, 0);
        if (Journal.Starts != 2 || Journal.Record(2) != 31 || Journal.Record(-2) != 29 ||
            Journal.Follow(1) != 49 || Journal.Follow(-1) != 51)
            throw new InvalidDataException("Unexpected cached exception graph identity");
        Invoke(Journal.Relay, direct ? 0 : 1);
        Invoke(Journal.Relay, 0, 1, 1, 0);
        Invoke(Journal.Disconnect, 1);
        Invoke(Journal.Follow, 1, -1);
        Invoke(Journal.Connect, 0);
        Invoke(Journal.Follow, 1, -1);
        Invoke(Journal.Disconnect, -1, 1);
        if (Journal.Relay(0) != 11 || Journal.Relay(1) != 11 ||
            Journal.Follow(1) != 0 || Journal.Follow(-1) != 0 || Journal.Starts != 2)
            throw new InvalidDataException("Unexpected graph after rethrow or removal");
        Invoke(Journal.Attach, 1);
        Invoke(Snapshot.Collect, 0);
        Invoke(Journal.Attach, 2, 2, 3);
        Invoke(Journal.Attach, 2);
        if (Journal.Attach(2) != 0 || Journal.Starts != 2)
            throw new InvalidDataException("Unexpected retained late exception");
        Invoke(Journal.Lifetime, 1);
        Invoke(Journal.Drain, 0);
        Invoke(Journal.Lifetime, 2, 3);
        Invoke(Journal.Drain, 0);
        if (Journal.Released != 0) throw new InvalidDataException("Lost retained graph");
        Invoke(Journal.Lifetime, 4);
        Invoke(Journal.Drain, 0);
        if (Journal.Released != 1) throw new InvalidDataException("Expected parent only");
        Invoke(Journal.Lifetime, 5, 6);
        Invoke(Journal.Drain, 0);
        if (Journal.Released != 11) throw new InvalidDataException("Expected parent and child");
        Invoke(Journal.Lifetime, 1, 2, 3, 4);
        Invoke(Journal.Attach, 1, 2, 3);
        Invoke(Journal.Divide, 0, 1);
        Invoke(Journal.Lifetime, 6);
        Invoke(Journal.Drain, 0);
        if (Journal.Released != 22 || errors != 12)
            throw new InvalidDataException("Failed to release graph after batch error");
        Invoke(Journal.Fork, 1, 2, 3, 4);
        Invoke(Journal.Drop, direct ? 1 : -1, direct ? -1 : 1);
        Invoke(Journal.Drain, 0);
        Invoke(Journal.Survives, 0);
        if (Journal.Released != 122 || Journal.Survives(0) != 1000)
            throw new InvalidDataException("Unexpected rethrown cause lifetime");
        Invoke(Counter.Add, direct ? 101 : -49);
        Invoke(Counter.Read, 0);
        Console.WriteLine(Environment.Version);
        Console.WriteLine($"{calls} {rows} {errors}");
    }
}
