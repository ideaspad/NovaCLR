using System;
using System.Threading;
using Shared;

public static class Program
{
    private static void Step(int phase, int guest, string name, int input, Func<int, int> fn)
    {
        int value = fn(input);
        Console.WriteLine($"{phase} {guest} {name} {input} 0 {value}");
    }

    private static void RunThread(Action body)
    {
        Exception error = null;
        var t = new Thread(() =>
        {
            try { body(); }
            catch (Exception e) { error = e; }
        });
        t.Start();
        t.Join();
        if (error != null) throw error;
    }

    public static void Main()
    {
        // Phase 0: Worker 0 seeds a ThreadStatic string and exits (tests recycled slot ID safety).
        RunThread(() =>
        {
            Step(0, 1, "SeedThreadString", 5, Guest.SeedThreadString);
        });

        // Phase 1: Main thread reclaims Worker 0, allocates shared Gauge into recycled slot ID,
        // verifies peer GC retains it, then exercises cross-assembly ThreadStatic class fields & cctors.
        Step(1, 0, "ReclaimPing", 1, Home.ReclaimPing);
        Step(1, 1, "InstallRecycledShared", 77, Guest.InstallRecycledShared);
        Step(1, 1, "CheckRecycledAlive", 0, Guest.CheckRecycledAlive);
        Step(1, 0, "ReadRecycledShared", 0, Home.ReadRecycledShared);
        Step(1, 1, "ReadFrozen", 0, Guest.ReadFrozen);
        Step(1, 1, "InstallLocals", 13, Guest.InstallLocals);
        Step(1, 0, "ReadBoxLocal", 0, Home.ReadBoxLocal);
        Step(1, 0, "ReadTypedItem", 0, Home.ReadTypedItem);
        Step(1, 0, "ReadPlainLocal", 0, Home.ReadPlainLocal);
        Step(1, 1, "MutateViaRef", 4, Guest.MutateViaRef);
        Step(1, 1, "RefAssign", 1, Guest.RefAssign);
        Step(1, 0, "ReadPlainLocal", 0, Home.ReadPlainLocal);
        Step(1, 1, "ReadLocals", 0, Guest.ReadLocals);
        Step(1, 1, "TouchInits", 0, Guest.TouchInits);
        Step(1, 0, "ReadInitBox", 0, Home.ReadInitBox);
        Step(1, 0, "ReadInitPlain", 0, Home.ReadInitPlain);
        Step(1, 0, "Starts", 0, Home.Starts);

        // Phase 2: Worker 1 sees null for all ThreadStatic class slots (including InitBox/InitPlain),
        // sees shared fields intact without re-running cctors, writes its own observed Gauge,
        // spawns nested Worker 2 (Phase 3), then confirms Worker 1's slots survived Worker 2's exit (Phase 4).
        RunThread(() =>
        {
            Step(2, 1, "ReadLocals", 0, Guest.ReadLocals);
            Step(2, 0, "ReadBoxLocal", 0, Home.ReadBoxLocal);
            Step(2, 0, "ReadPlainLocal", 0, Home.ReadPlainLocal);
            Step(2, 1, "TouchInits", 0, Guest.TouchInits);
            Step(2, 0, "Starts", 0, Home.Starts);
            Step(2, 1, "InstallWorkerObserved", 61, Guest.InstallWorkerObserved);
            Step(2, 1, "SetInitLocals", 71, Guest.SetInitLocals);
            Step(2, 1, "WorkerAlive", 0, Guest.WorkerAlive);
            Step(2, 0, "ReadBoxLocal", 0, Home.ReadBoxLocal);

            RunThread(() =>
            {
                Step(3, 1, "ReadLocals", 0, Guest.ReadLocals);
                Step(3, 1, "TouchInits", 0, Guest.TouchInits);
                Step(3, 1, "InstallLocals", 83, Guest.InstallLocals);
                Step(3, 1, "SetInitLocals", 85, Guest.SetInitLocals);
                Step(3, 1, "ReadLocals", 0, Guest.ReadLocals);
                Step(3, 0, "ReadInitBox", 0, Home.ReadInitBox);
            });

            Step(4, 1, "ReadLocals", 0, Guest.ReadLocals);
            Step(4, 1, "TouchInits", 0, Guest.TouchInits);
            Step(4, 1, "WorkerAlive", 0, Guest.WorkerAlive);
        });

        // Phase 5: Immediately after Worker 1 exits, Guest.WorkerAlive runs peer GC BEFORE any Store
        // method is invoked! Dead Worker 1's ThreadStatic Gauge must NOT be rooted!
        // Meanwhile Main thread's own ThreadStatic class slots and RecycledShared must all be intact.
        Step(5, 1, "WorkerAlive", 0, Guest.WorkerAlive);
        Step(5, 1, "CheckRecycledAlive", 0, Guest.CheckRecycledAlive);
        Step(5, 1, "ReadLocals", 0, Guest.ReadLocals);
        Step(5, 0, "ReadBoxLocal", 0, Home.ReadBoxLocal);
        Step(5, 0, "ReadPlainLocal", 0, Home.ReadPlainLocal);
        Step(5, 1, "TouchInits", 0, Guest.TouchInits);
        Step(5, 0, "ReadInitBox", 0, Home.ReadInitBox);
        Step(5, 0, "ReadInitPlain", 0, Home.ReadInitPlain);
        Step(5, 0, "Starts", 0, Home.Starts);
        Step(5, 1, "RefAssign", 0, Guest.RefAssign);
        Step(5, 0, "ReadBoxLocal", 0, Home.ReadBoxLocal);
        Step(5, 0, "ClearAllLocals", 0, Home.ClearAllLocals);
        Step(5, 0, "ClearRecycledShared", 0, Home.ClearRecycledShared);
        Step(5, 1, "ClearWorkerRef", 0, Guest.ClearWorkerRef);
        Step(5, 1, "ReadLocals", 0, Guest.ReadLocals);
    }
}
