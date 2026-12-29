using System;
using System.Threading.Tasks;

public static class Arguments
{
    const long Key = 0x721356784396ABCDL;
    const double Marker = -76543210987.125;

    static int count;
    static int stage;
    static TaskCompletionSource<long> left;
    static TaskCompletionSource<long> right;
    static TaskCompletionSource<double> price;
    static TaskCompletionSource<bool> choose;
    static ValueTask<double> saved;

    static long Word(int x) => Key ^ ((long)x << 32) ^ (uint)x;

    // First use is not declaration order. The saved return is computed
    // from the original arguments after both awaiters have been cleared.
    static async ValueTask<long> Blend(ValueTask<double> factor, long salt, ValueTask<long> item)
    {
        try
        {
            long initial = await item;
            GC.Collect();
            double multiplier = await factor;
            GC.Collect();
            if (initial != item.Result || multiplier != factor.Result || multiplier != Marker) return 0;
            return initial ^ salt;
        }
        finally { count++; }
    }

    static async ValueTask<long> Relay(int add, ValueTask<long> item, ValueTask<double> factor, long salt)
    {
        long decoded = await Blend(factor, salt, item);
        GC.Collect();
        long restored = await Blend(factor, decoded, item);
        return restored == salt && (item.Result ^ salt) == decoded ? decoded + add : 0;
    }

    public static int Nested(int x)
    {
        count = 0;
        var number = new TaskCompletionSource<long>();
        var scale = new TaskCompletionSource<double>();
        var result = Relay(x, new ValueTask<long>(number.Task), new ValueTask<double>(scale.Task), Key);
        if (result.IsCompleted || count != 0) return -101;
        GC.Collect();
        number.SetResult(Word(x));
        if (result.IsCompleted || count != 0) return -102;
        GC.Collect();
        scale.SetResult(Marker);
        if (!result.IsCompletedSuccessfully || count != 2) return -103;
        return result.GetAwaiter().GetResult() == (Word(x) ^ Key) + x ? x + 101 : -104;
    }

    public static int Interleave(int x)
    {
        count = 0;
        var a = new TaskCompletionSource<long>();
        var b = new TaskCompletionSource<double>();
        long key = Word(x);
        var first = Blend(new ValueTask<double>(Marker), key, new ValueTask<long>(a.Task));
        var second = Blend(new ValueTask<double>(b.Task), ~key, new ValueTask<long>(Key));
        if (first.IsCompleted || second.IsCompleted || count != 0) return -105;
        GC.Collect();
        b.SetResult(Marker);
        if (first.IsCompleted || !second.IsCompletedSuccessfully || second.Result != (Key ^ ~key)) return -106;
        GC.Collect();
        a.SetResult(Key + 1);
        if (count != 2 || first.Result != ((Key + 1) ^ key) || second.Result != (Key ^ ~key)) return -107;
        return x + 103;
    }

    public static int Fault(int x)
    {
        count = 0;
        var scale = new TaskCompletionSource<double>();
        var fault = new InvalidOperationException("input");
        var result = Relay(x, new ValueTask<long>(Word(x)), new ValueTask<double>(scale.Task), -Key);
        if (result.IsCompleted || count != 0) return -108;
        GC.Collect();
        scale.SetException(fault);
        if (!result.IsFaulted || count != 1) return -109;
        try { return result.GetAwaiter().GetResult() == 0 ? -110 : -111; }
        catch (InvalidOperationException ex) { return ex == fault ? x + 107 : -112; }
    }

    // Both long inputs have the same closed type but distinct task identities.
    static async ValueTask<double> Pick(ValueTask<long> last, Task<bool> enabled,
                                        ValueTask<long> first, ValueTask<double> value)
    {
        stage = 1;
        bool use = await enabled;
        stage = 2;
        long a = await first;
        stage = 3;
        double amount = await value;
        stage = 4;
        long b = await last;
        GC.Collect();
        if (!use || a != Key || b != ~Key || first.Result != a || last.Result != b || value.Result != amount)
            return 0.0;
        stage = 5;
        return amount;
    }

    public static int Start(int x)
    {
        if (x == 0)
        {
            left = new TaskCompletionSource<long>();
            right = new TaskCompletionSource<long>();
            price = new TaskCompletionSource<double>();
            choose = new TaskCompletionSource<bool>();
            saved = Pick(new ValueTask<long>(right.Task), choose.Task, new ValueTask<long>(left.Task),
                         new ValueTask<double>(price.Task));
        }
        GC.Collect();
        return !saved.IsCompleted && stage == 1 ? x + 109 : -113;
    }

    public static int Choose(int x)
    {
        if (x == 0) choose.SetResult(true);
        GC.Collect();
        return !saved.IsCompleted && stage == 2 ? x + 113 : -114;
    }

    public static int Left(int x)
    {
        if (x == 0) left.SetResult(Key);
        GC.Collect();
        return !saved.IsCompleted && stage == 3 ? x + 127 : -115;
    }

    public static int Price(int x)
    {
        if (x == 0) price.SetResult(Marker);
        GC.Collect();
        return !saved.IsCompleted && stage == 4 ? x + 131 : -116;
    }

    public static int Right(int x)
    {
        if (x == 0) right.SetResult(~Key);
        GC.Collect();
        return saved.IsCompletedSuccessfully && stage == 5 && saved.Result == Marker ? x + 137 : -117;
    }

    static async ValueTask<double> Publish(TaskCompletionSource<double> receiver, double basis,
                                           ValueTask<bool> enabled, Task<int> number)
    {
        int value = await number;
        bool use = await enabled;
        GC.Collect();
        double result = use ? basis + value : basis - value;
        receiver.SetResult(result);
        return result;
    }

    public static int PublishResult(int x)
    {
        var number = new TaskCompletionSource<int>();
        var gate = new TaskCompletionSource<bool>();
        var receiver = new TaskCompletionSource<double>();
        var work = Publish(receiver, Marker, new ValueTask<bool>(gate.Task), number.Task);
        if (work.IsCompleted || receiver.Task.IsCompleted) return -118;
        number.SetResult(x);
        GC.Collect();
        if (work.IsCompleted || receiver.Task.IsCompleted) return -119;
        gate.SetResult(x >= 0);
        GC.Collect();
        double expected = x >= 0 ? Marker + x : Marker - x;
        if (!work.IsCompletedSuccessfully || work.Result != expected) return -120;
        return receiver.Task.GetAwaiter().GetResult() == expected ? x + 139 : -121;
    }
}
