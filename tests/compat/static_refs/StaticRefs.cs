public sealed class Pair
{
    public int First;
    public int Second;
}

public delegate int Step(int delta);

public static class StaticRefs
{
    private static string text;
    private static int[] items;
    private static int[] previous;
    private static Pair current;
    private static Pair saved;
    private static Step action;
    private static int changes;

    public static int SetText(int x)
    {
        text = x < 0 ? "海🌊" : "wind";
        return x;
    }

    public static int TextLength(int x) => text is null ? -1 : text.Length;
    public static int Letter(int x) => text[x];

    public static int MakeArray(int x)
    {
        items = new int[2];
        items[0] = x;
        items[1] = -x;
        return x;
    }

    public static int Item(int x) => items is null ? -1 : items[x];

    public static int SaveArray(int x)
    {
        previous = items;
        return previous[x];
    }

    public static int ChangeArray(int x)
    {
        previous[1] = previous[1] + x;
        return previous[1];
    }

    public static int ReleaseArray(int x)
    {
        items = null;
        return x;
    }

    public static int MakePair(int x)
    {
        current = new Pair { First = x, Second = x + 10 };
        return x;
    }

    public static int First(int x) => current is null ? -1 : current.First;
    public static int Second(int x) => current.Second;

    public static int SavePair(int x)
    {
        saved = current;
        return x;
    }

    public static int ChangeFirst(int x) => saved.First += x;
    public static int ChangeSecond(int x) => current.Second -= x;
    public static int Together(int x) => 100 * saved.First + current.Second;

    private static int Add(int x) => changes += x;

    public static int BindStatic(int x)
    {
        changes = x;
        action = new Step(Add);
        return x;
    }

    public static int BindClosure(int x)
    {
        int total = x;
        action = delta =>
        {
            changes++;
            total += delta;
            return total;
        };
        return x;
    }

    public static int IsBound(int x) => action is null ? 0 : 1;
    public static int Apply(int x) => action(x);
    public static int Changes(int x) => changes;

    public static int Clear(int x)
    {
        action = null;
        return changes;
    }

    private static Step left;
    private static Step right;

    private static Step Capture(int value)
    {
        return delta =>
        {
            changes++;
            value += delta;
            return value;
        };
    }

    public static int BindTwins(int x)
    {
        left = Capture(x);
        right = Capture(-x);
        return changes;
    }

    public static int Left(int x) => left(x);
    public static int Right(int x) => right(x);
    public static int Both(int x) => left(x) * 100 + right(-x);

    public static int MoveRight(int x)
    {
        left = right;
        right = null;
        changes = 0;
        return x;
    }

    public static int HasRight(int x) => right is null ? 0 : 1;

    public static int Seed;
    public static int Order;
    public static int Zero;
    public static int Failures;
    public static Pair Witness;

    public static int Prepare(int x)
    {
        Seed = x;
        return Order;
    }

    public static int StartA(int x) => MixedA.Pure(x);
    public static int StartB(int x) => MixedB.Pure(x);
    public static int History(int x) => Order;
    public static int Label(int x) => MixedA.Text is null ? -1 : MixedA.Text.Length;
    public static int ReadA(int x) => MixedA.Item.First + MixedA.Number;
    public static int ReadB(int x) => MixedB.Values[0];
    public static int Update(int x) => MixedB.Transform(x);

    public static int Reset(int x)
    {
        MixedA.Item.First = 0;
        MixedA.Number = 0;
        MixedA.Text = null;
        MixedB.Values[0] = 0;
        return Order;
    }

    public static int Trigger(int x) => BrokenRefs.Pure(x);
    public static int Retry(int x) => BrokenRefs.Ready;
    public static int Attempts(int x) => Failures;
    public static int Evidence(int x) => Witness is null ? 0 : Witness.First;

    public static int Repair(int x)
    {
        Zero = 1;
        Witness.First = x;
        return Failures;
    }
}

public static class MixedA
{
    public static Pair Item;
    public static string Text;
    public static int Number;

    static MixedA()
    {
        StaticRefs.Order = StaticRefs.Order * 10 + 1;
        Item = new Pair { First = StaticRefs.Seed };
        Text = StaticRefs.Seed < 0 ? "sea" : "wind";
        Number = 11;
    }

    public static int Pure(int x) => x + 1;
}

public static class MixedB
{
    public static int[] Values;
    public static Step Transform;

    static MixedB()
    {
        StaticRefs.Order = StaticRefs.Order * 10 + 2;
        Values = new int[1];
        Values[0] = StaticRefs.Seed + 5;
        Transform = new Step(Change);
    }

    public static int Pure(int x) => x + 2;

    private static int Change(int x)
    {
        Values[0] = Values[0] + x;
        return Values[0] + MixedA.Item.First;
    }
}

public static class BrokenRefs
{
    public static int Ready;

    static BrokenRefs()
    {
        StaticRefs.Failures++;
        StaticRefs.Witness = new Pair { First = StaticRefs.Seed };
        Ready = 37 / StaticRefs.Zero;
    }

    public static int Pure(int x) => x + 3;
}
