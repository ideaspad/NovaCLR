using System;
using Shared;

static class Oracle
{
    static void Check(int image, string entry, Func<int, int> call, int x, int expected)
    {
        int result = call(x);
        if (result != expected) throw new InvalidOperationException($"{entry} expected {expected}, got {result}");
        Console.WriteLine($"{image} {entry} {x} {result}");
    }

    static void Joined(System.Threading.ThreadStart body)
    {
        var thread = new System.Threading.Thread(body);
        thread.Start();
        thread.Join();
    }

    const int NaNBits = 0x7fc12345;

    static void Parts(string entry, Func<int, int> call, int x)
    {
        int[] expected = x == 0 ? new int[9] :
            [x, ~x, x, 0x11223344, ~x, unchecked((int)0xfedcba98), x,
             x < 0 ? 0 : x, x < 0 ? int.MinValue : 0x7ff81234];
        for (int n = 0; n != expected.Length; ++n) Check(1, entry, call, n, expected[n]);
    }

    static void Threads()
    {
        Check(1, "ThreadValue", Guest.ThreadValue, 0, 0);
        Check(1, "ThreadAdd", Guest.ThreadAdd, 257, 1);
        Check(0, "ReadThread", Home.ReadThread, 0, 1);
        Check(0, "SeedBytes", Home.SeedBytes, 127, 127127);
        Check(1, "SeedWords", Guest.SeedWords, 32768, -327647232);
        Joined(() =>
        {
            Check(1, "ThreadValue", Guest.ThreadValue, 0, 0);
            Check(1, "ThreadAdd", Guest.ThreadAdd, -2, -2);
            Check(0, "ReadThread", Home.ReadThread, 0, -2);
            Check(1, "ReadSlots", Guest.ReadSlots, 0, 127127);
            Check(1, "ShiftSlots", Guest.ShiftSlots, 1, -127872);
            Check(0, "LocalSlots", Home.LocalSlots, 0, -127872);
            Check(0, "Runs", Home.Runs, 0, 2);
            Joined(() =>
            {
                Check(1, "ThreadValue", Guest.ThreadValue, 0, 0);
                Check(1, "ReadSlots", Guest.ReadSlots, 0, 0);
                Check(1, "ShiftSlots", Guest.ShiftSlots, -129, 127127);
                Check(1, "ReadWords", Guest.ReadWords, 0, -327647232);
                Check(0, "LocalWords", Home.LocalWords, 0, -327647232);
                Check(1, "ShiftWords", Guest.ShiftWords, 32768, 0);
                Check(1, "ShiftWords", Guest.ShiftWords, -1, 55535);
                Check(0, "Runs", Home.Runs, 0, 4);
                Check(1, "ThreadFault", Guest.ThreadFault, 0, -11);
                Check(0, "Adjust", Home.Adjust, 7, 100);
            });
            Check(1, "ThreadAdd", Guest.ThreadAdd, 1, -1);
            Check(1, "ReadSlots", Guest.ReadSlots, 0, -127872);
            Check(1, "ReadWords", Guest.ReadWords, 0, 0);
            Check(1, "ThreadFault", Guest.ThreadFault, 0, -11);
            Check(0, "Adjust", Home.Adjust, 7, 100);
        });
        Check(1, "ThreadValue", Guest.ThreadValue, 0, 1);
        Check(1, "ReadSlots", Guest.ReadSlots, 0, 0);
        Check(1, "ReadWords", Guest.ReadWords, 0, 0);
        Check(1, "InitialSlots", Guest.InitialSlots, 0, 127127);
        Check(1, "InitialWords", Guest.InitialWords, 0, -327647232);
        Check(1, "ShiftSlots", Guest.ShiftSlots, 257, 1001);
        Check(1, "ShiftWords", Guest.ShiftWords, 1, 10001);
        Joined(() =>
        {
            Check(1, "ThreadValue", Guest.ThreadValue, 0, 0);
            Check(1, "ShiftSlots", Guest.ShiftSlots, -1, -745);
            Check(1, "ShiftWords", Guest.ShiftWords, -1, 55535);
            Check(0, "LocalSlots", Home.LocalSlots, 0, -745);
            Check(0, "LocalWords", Home.LocalWords, 0, 55535);
            Check(1, "ThreadFault", Guest.ThreadFault, 0, -11);
        });
        Check(1, "ThreadValue", Guest.ThreadValue, 0, 1);
        Check(1, "ReadSlots", Guest.ReadSlots, 0, 1001);
        Check(1, "ReadWords", Guest.ReadWords, 0, 10001);
        Check(0, "LocalSlots", Home.LocalSlots, 0, 1001);
        Check(0, "LocalWords", Home.LocalWords, 0, 10001);
        Check(0, "Runs", Home.Runs, 0, 4);
        Check(0, "Adjust", Home.Adjust, 1, 100);

        Check(1, "SetNumbers", Guest.SetNumbers, NaNBits, NaNBits);
        Check(0, "SignedHigh", Home.SignedHigh, 0, 0x11223344);
        Check(0, "UnsignedHigh", Home.UnsignedHigh, 0, unchecked((int)0xfedcba98));
        Parts("Values", Guest.Values, NaNBits);
        Joined(() =>
        {
            Parts("Initials", Guest.Initials, NaNBits);
            Parts("Locals", Guest.Locals, NaNBits);
            Check(0, "Runs", Home.Runs, 0, 10);
            Check(1, "SetLocals", Guest.SetLocals, int.MinValue, int.MinValue);
            Parts("Locals", Guest.Locals, int.MinValue);
            Check(0, "LocalBits", Home.LocalBits, 0, int.MinValue);
            Joined(() =>
            {
                Parts("Locals", Guest.Locals, 0);
                Check(1, "SetLocals", Guest.SetLocals, 1, 1);
                Parts("Locals", Guest.Locals, 1);
                Check(0, "LocalBits", Home.LocalBits, 0, 1);
            });
            Parts("Locals", Guest.Locals, int.MinValue);
            Parts("Initials", Guest.Initials, NaNBits);
        });
        Parts("Locals", Guest.Locals, 0);
        Parts("Initials", Guest.Initials, NaNBits);
        Check(0, "Runs", Home.Runs, 0, 10);
        Parts("Values", Guest.Values, NaNBits);
    }

    static void Main(string[] args)
    {
        if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();
        if (args.Length != 0)
        {
            Threads();
            return;
        }
        Check(0, "ReadBytes", Home.ReadBytes, 0, 0);
        Check(0, "SeedBytes", Home.SeedBytes, 255, -745);
        Check(1, "ReadBytes", Guest.ReadBytes, 0, -745);
        Check(1, "BumpBytes", Guest.BumpBytes, 2, 1001);
        Check(0, "ReadBytes", Home.ReadBytes, 0, 1001);
        Check(1, "BumpBytes", Guest.BumpBytes, 127, -127872);
        Check(0, "ReadBytes", Home.ReadBytes, 0, -127872);
        Check(0, "SeedWords", Home.SeedWords, -1, 55535);
        Check(1, "BumpWords", Guest.BumpWords, 1, 0);
        Check(1, "SeedWords", Guest.SeedWords, 32768, -327647232);
        Check(0, "ReadWords", Home.ReadWords, 0, -327647232);
        Check(1, "BumpWords", Guest.BumpWords, -1, 327702767);
        Check(0, "ReadWords", Home.ReadWords, 0, 327702767);
        Check(1, "Frozen", Guest.Frozen, 0, 0);
        Check(1, "ThreadValue", Guest.ThreadValue, 0, 0);
        Check(1, "ThreadAdd", Guest.ThreadAdd, 128, -128);
        Check(0, "ReadThread", Home.ReadThread, 0, -128);
        Check(1, "ThreadAdd", Guest.ThreadAdd, -1, 127);
        Check(0, "ReadThread", Home.ReadThread, 0, 127);
        Check(0, "Configure", Home.Configure, 2, 0);
        Check(1, "AddFirst", Guest.AddFirst, 1, -127);
        Check(0, "LocalByte", Home.LocalByte, 0, -127);
        Check(1, "InitialByte", Guest.InitialByte, 0, -128);
        Check(1, "AddFirst", Guest.AddFirst, -2, 127);
        Check(0, "LocalByte", Home.LocalByte, 0, 127);
        Check(0, "Configure", Home.Configure, 0, 100142);
        Check(1, "Fault", Guest.Fault, 9, -777);
        Check(0, "Configure", Home.Configure, 7, 201242);
        Check(0, "LocalFault", Home.LocalFault, 0, -2);
        Check(1, "Fault", Guest.Fault, 3, -777);
        Check(1, "SameFailure", Guest.SameFailure, 0, 1);
        Check(0, "Configure", Home.Configure, 7, 201242);
        Check(0, "LocalWord", Home.LocalWord, 0, 32767);
        Check(1, "ChangeWord", Guest.ChangeWord, 32768, -32768);
        Check(0, "LocalWord", Home.LocalWord, 0, -32768);
        Check(0, "Configure", Home.Configure, 7, 312312);
        Check(1, "OtherByte", Guest.OtherByte, 0, 128);
        Check(0, "Configure", Home.Configure, 7, 523412);
        Check(1, "InitialByte", Guest.InitialByte, 0, -128);

        Check(1, "SetNumbers", Guest.SetNumbers, NaNBits, NaNBits);
        Parts("Values", Guest.Values, NaNBits);
        Parts("Initials", Guest.Initials, NaNBits);
        Parts("Locals", Guest.Locals, NaNBits);
        Check(0, "Runs", Home.Runs, 0, 6);
        Check(1, "SetNumbers", Guest.SetNumbers, int.MinValue, int.MinValue);
        Parts("Values", Guest.Values, int.MinValue);
        Parts("Initials", Guest.Initials, NaNBits);
        Check(1, "SetLocals", Guest.SetLocals, 1, 1);
        Parts("Locals", Guest.Locals, 1);
        Check(1, "EditNumbers", Guest.EditNumbers, 3, int.MinValue + 3);
        Check(0, "CheckEdits", Home.CheckEdits, 3, 1);
    }
}
