using System;
using System.Reflection;

public interface IRoot<T>
{
    int Read(T x) => 17;
    T Echo(T x) => x;
    int Spare(T x) => 27;
    int Count(int x) => Tally<T>.Next(x);
}

public interface ILeft<T> : IRoot<T> { int IRoot<T>.Read(T x) => 31; }
public interface IRight<T> : IRoot<T> { int IRoot<T>.Read(T x) => 43; }
public interface IJoin<T> : ILeft<T>, IRight<T> { int IRoot<T>.Read(T x) => 59; }
public interface IBlocked<T> : IRoot<T> { abstract int IRoot<T>.Read(T x); }
public interface IRestore<T> : IBlocked<T> { int IRoot<T>.Read(T x) => 67; }
public interface IAlternate<T> : IRoot<T> { int IRoot<T>.Spare(T x) => 71; }
public interface IPath<T> : ILeft<T> { }
public interface IPlain : IRoot<int> { int IRoot<int>.Read(int x) => x - 37; }
public interface IEmpty : IRoot<int> { }
public interface IDiamond : IEmpty, IPlain { }
public interface IRefined : IPlain { int IRoot<int>.Read(int x) => x + 73; }

public class Plain : IRoot<int> { }
public sealed class Inherited : Plain { }
public sealed class Extra : Plain, IRefined { }
public sealed class Distant : IPath<int>, IEmpty { }
public sealed class Diamond : IDiamond { }
public sealed class Joined : IJoin<int> { }
public sealed class Reversed : IRight<int>, ILeft<int>, IJoin<int> { }
public sealed class Restored : IRestore<int> { }
public sealed class Dual : ILeft<int>, IRight<uint> { }
public sealed class Unsigned : IRoot<uint> { }
public sealed class Winner : ILeft<int>, IRight<int> { public int Read(int x) => x + 89; }
public sealed class Explicit : IJoin<int> { int IRoot<int>.Read(int x) => x - 91; }

public interface IAbstract<T> { int Offset(T x); }
public interface IFilled<T> : IAbstract<T> { int IAbstract<T>.Offset(T x) => 101; }
public sealed class Filled : IFilled<int> { }

public static class Tally<T>
{
    private static int _calls;
    public static int Next(int x) => x + ++_calls;
}

public sealed class Shared : IRoot<int>, IRoot<uint> { }

public interface IMixed<T>
{
    int Label(T x) => 107;
    static virtual int Score(int x) => x + 109;
}

public interface ICustom<T> : IMixed<T>
{
    int IMixed<T>.Label(T x) => 113;
    static int IMixed<T>.Score(int x) => x + 127;
}

public sealed class MixedClass : ICustom<int> { }
public readonly struct MixedStruct : ICustom<int> { }

public interface IPair<T>
{
    T First<U>(T owner, U method) => owner;
    U Second<U>(T owner, U method) => method;
    int Rank<U>(T owner, U method, int x) => x + 13;
    int Rank<U>(U method, T owner, int x) => x + 23;
    int Rank<U, V>(T owner, U method, int x) => x + 29;
    int Spare<U>(T owner, U method, int x) => x + 101;
    T Check<U>(T owner, U method) where U : class => owner;
    int State<U>(int x) => Tally<T>.Next(x) * 3 + Tally<U>.Next(x);
}

public interface IBranch<T> : IPair<T>
{
    int IPair<T>.Rank<U>(T owner, U method, int x) => x + 31;
}

public interface IRefine<A, B> : IBranch<B>
{
    int IPair<B>.Rank<U>(B owner, U method, int x) => Tally<A>.Next(x) + 41;
}

public interface IReversePair<T> : IPair<T>
{
    int IPair<T>.Rank<U>(U method, T owner, int x) => x + 103;
}
public interface IRival<T> : IPair<T>
{
    int IPair<T>.Rank<U>(T owner, U method, int x) => x + 107;
}
public interface IChoose<T> : IBranch<T>, IRival<T>
{
    int IPair<T>.Rank<U>(T owner, U method, int x) => x + 109;
}
public interface IBackup<T> : IPair<T>
{
    int IPair<T>.Spare<U>(T owner, U method, int x) => x + 113;
}
public sealed class NumberPair : IPair<int> { }
public sealed class PairReverse : IReversePair<int> { }
public sealed class PairChoice : IChoose<int> { }
public sealed class PairOther : IRefine<int, int> { }
public sealed class TextPair : IPair<string> { }
public sealed class PairBranch : IBranch<int> { }
public sealed class PairRefined : IRefine<string, int> { }
public sealed class PairDual : IPair<int>, IPair<string> { }
public class PairBase : IBranch<int>
{
    public virtual int Rank<U>(int owner, U method, int x) => x + 53;
    public virtual int Rank<U, V>(int owner, U method, int x) => x + 97;
}
public sealed class PairChild : PairBase
{
    public override int Rank<U>(int owner, U method, int x) => x + 67;
}
public sealed class PairHidden : PairBase
{
    public new int Rank<U>(int owner, U method, int x) => x + 73;
}
public sealed class PairExplicit : IBranch<int>
{
    int IPair<int>.Rank<U>(int owner, U method, int x) => x + 83;
}

public static class ValueCounter<T>
{
    private static int _calls;
    public static int Next(int x) => x + ++_calls;
}

public interface ILevel<T>
{
    int Plus(T n, int x) => x + 11;
    T Take(T n) => n;
    U Return<U>(T n, U y) => y;
    int State<U>(int x) => ValueCounter<T>.Next(x) + 3 * ValueCounter<U>.Next(x);
    int Spare(T n, int x) => x + 13;
}
public interface IAbove<T> : ILevel<T>
{
    int ILevel<T>.Plus(T n, int x) => x + 17;
}
public interface IOtherLevel<T> : ILevel<T>
{
    int ILevel<T>.Plus(T n, int x) => x + 61;
}
public interface ILevelChoice<T> : IAbove<T>, IOtherLevel<T>
{
    int ILevel<T>.Plus(T n, int x) => x + 67;
}
public interface IAlternative<T> : ILevel<T>
{
    int ILevel<T>.Spare(T n, int x) => x + 71;
}
public readonly struct ValueChoice<T> : ILevelChoice<T>
{
    public readonly T Value;
}
public readonly struct Passive<T> : ILevel<T>
{
    public readonly T Value;
}
public readonly struct Raised<T> : IAbove<T>
{
    public readonly T Value;
}
public readonly struct Measured<T> : IAbove<T>
{
    public readonly T Value;
    public int Plus(T n, int x) => x + 23;
    public int Plus(int n, int x) => x + 25;
    public T Take(T n) => n;
    public U Return<U>(T n, U y) => y;
}
public readonly struct Declared<T> : ILevel<T>
{
    public readonly T Value;
    int ILevel<T>.Plus(T n, int x) => x + 29;
}
public struct Offset<T> : IAbove<T>
{
    public T Value;
    public int Shift;
    public readonly int Plus(T n, int x) => x + Shift;
    public readonly T Take(T n) => Value;
}
public readonly struct Fixed<T> : ILevel<int>
{
    public readonly T Value;
    public int Plus(int n, int x) => x + 31;
}
public readonly struct SingleValue : ILevel<int>
{
    public readonly int Value;
}

public static class DefaultApp
{
    public static int PlainValue(int x) => ((IRoot<int>)new Plain()).Read(x) + x;
    public static int EchoValue(int x) => ((IRoot<int>)new Plain()).Echo(x);
    public static int Inherit(int x) => ((IRoot<int>)new Inherited()).Read(x) - x;
    public static int Derived(int x) => ((IRoot<int>)new Extra()).Read(x);
    public static int Forward(int x) => ((IRoot<int>)new Distant()).Read(x) + x;
    public static int Single(int x) => ((IRoot<int>)new Diamond()).Read(x);
    public static int Unique(int x) => ((IRoot<int>)new Joined()).Read(x) + 3 * x;
    public static int Reverse(int x) => ((IRoot<int>)new Reversed()).Read(x) - x;
    public static int Reabstract(int x) => ((IRoot<int>)new Restored()).Read(x) + 5 * x;
    public static int PreferClass(int x) => ((IRoot<int>)new Winner()).Read(x);
    public static int PreferExplicit(int x) => ((IRoot<int>)new Explicit()).Read(x);
    public static int UnsignedValue(int x) => ((IRoot<uint>)new Unsigned()).Read((uint)x) + x;
    public static int Both(int x)
    {
        var target = new Dual();
        return ((IRoot<int>)target).Read(x) * 7 + ((IRoot<uint>)target).Read((uint)x) + x;
    }

    public static int FilledValue(int x) => ((IAbstract<int>)new Filled()).Offset(x) + x;

    public static int SeparateState(int x)
    {
        var target = new Shared();
        return ((IRoot<int>)target).Count(x) * 5 + ((IRoot<uint>)target).Count(x)
            - ((IRoot<int>)target).Count(x + 1);
    }

    private static int StaticScore<T>(int x) where T : struct, IMixed<int> => T.Score(x);
    public static int MixedSlots(int x) => ((IMixed<int>)new MixedClass()).Label(x) + StaticScore<MixedStruct>(x);

    public static int FromType(int x) => ((IPair<int>)new NumberPair()).First<string>(x, "t");
    public static int FromMethod(int x) => ((IPair<string>)new TextPair()).Second<int>("u", x);
    public static int RootForward(int x) => ((IPair<int>)new NumberPair()).Rank<string>(x, "f", x);
    public static int BranchForward(int x) => ((IPair<int>)new PairBranch()).Rank<string>(x, "b", x);
    public static int BranchReverse(int x) => ((IPair<int>)new PairBranch()).Rank<string>("r", x, x);
    public static int Refined(int x) => ((IPair<int>)new PairRefined()).Rank<string>(x, "d", x);
    public static int ClassFirst(int x) => ((IPair<int>)new PairBase()).Rank<string>(x, "p", x);
    public static int ClassOverride(int x) => ((IPair<int>)new PairChild()).Rank<string>(x, "c", x);
    public static int ClassHidden(int x) => ((IPair<int>)new PairHidden()).Rank<string>(x, "h", x);
    public static int ClassExplicit(int x) => ((IPair<int>)new PairExplicit()).Rank<string>(x, "e", x);

    public static int SeparateArguments(int x)
    {
        var value = new PairDual();
        return ((IPair<int>)value).State<string>(x) - ((IPair<string>)value).State<int>(x + 1)
             + ((IPair<int>)value).State<int>(x + 2);
    }

    private static U ForwardPair<U>(int x, U y) => ((IPair<int>)new NumberPair()).Second<U>(x, y);
    public static int CallerParameter(int x) => ForwardPair(x, x + 1) - ForwardPair(x, "pair").Length;

    // Once U is int both overloads have the same stack types. Their original
    // signatures still use !0 and !!0 in different positions.
    private static int Matched<U>(U y, int x) => ((IPair<int>)new PairBranch()).Rank<U>(x, y, x);
    private static int Reversed<U>(U y, int x) => ((IPair<int>)new PairBranch()).Rank<U>(y, x, x);
    public static int MatchOrder(int x) => Matched(x, x) - Reversed(x, x);
    public static int MatchArity(int x) => ((IPair<int>)new PairChild()).Rank<string, int>(x, "s", x);
    public static int ReversePair(int x) => ((IPair<int>)new PairReverse()).Rank<string>("v", x, x);
    public static int PairDiamond(int x) => ((IPair<int>)new PairChoice()).Rank<string>(x, "j", x);
    public static int CheckArgument(int x) => ((IPair<int>)new NumberPair()).Check<string>(x, "k");

    public static int OwnerProjection(int x)
    {
        int a = ((IPair<int>)new PairRefined()).Rank<string>(x, "first", x);
        int b = ((IPair<int>)new PairOther()).Rank<string>(x, "second", x);
        return a - b;
    }

    private static int Eval<S, T>(S value, T n, int x) where S : struct, ILevel<T> => value.Plus(n, x);
    private static T Take<S, T>(S value, T n) where S : struct, ILevel<T> => value.Take(n);
    private static U Return<S, T, U>(S value, T n, U y) where S : struct, ILevel<T> => value.Return<U>(n, y);
    private static int State<S, T, U>(S value, int x) where S : struct, ILevel<T> => value.State<U>(x);
    public static int PassiveValue(int x) => Eval(default(Passive<int>), x, x);
    public static int AboveValue(int x) => Eval(default(Raised<int>), x, x);
    public static int ImplicitValue(int x) => Eval(default(Measured<int>), x, x);
    public static int ExplicitValue(int x) => Eval(default(Declared<int>), x, x);
    public static int SingleDefault(int x) => Eval(default(SingleValue), x, x);
    public static int MappedValue(int x) => Eval(default(Fixed<long>), x, x);
    public static int ReturnType(int x) => Take(default(Passive<int>), x);
    public static int ReturnMethod(int x) => Return(default(Passive<int>), x, x + 37);
    public static int ImplicitMethod(int x) => Return(default(Measured<int>), x, x + 41);
    public static int MultipleValue(int x) => Return(default(Passive<uint>), (uint)x, x + 43);
    public static int ValueOrder(int x)
    {
        _ = ValueCounter<int>.Next(x);
        return State<Passive<uint>, uint, int>(default, x)
             - State<Passive<int>, int, uint>(default, x + 1);
    }

    public static int ValueFields(int x)
    {
        Offset<int> data = default;
        data.Value = x + 47;
        data.Shift = x - 53;
        return Eval(data, x, x) + Take(data, x);
    }

    public static int ValueDiamond(int x) => Eval(default(ValueChoice<int>), x, x);
    public static int ValueWide(int x)
    {
        Offset<long> data = default;
        data.Value = ((long)x << 32) + 19;
        return (int)(Take(data, 0L) >> 32);
    }
    public static int ValueNarrow(int x)
    {
        Offset<short> data = default;
        data.Value = (short)(x - 73);
        return Take(data, (short)0);
    }
    public static int ValueFloat(int x) => (int)Take(default(Passive<double>), (double)(x % 127));
    public static int ValueString(int x) => Return(default(Passive<long>), (long)x, "answer").Length + x;
    public static int ValueUnsigned(int x) => (int)Take(default(Measured<uint>), (uint)x);

    public static void Main(string[] args)
    {
        Console.WriteLine(Environment.Version);
        if (args.Length != 0) { Sites.Read(); return; }
        foreach (var method in typeof(DefaultApp).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.ReturnType != typeof(int)) continue;
            int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
            var f = method.CreateDelegate<Func<int, int>>();
            Console.WriteLine("DefaultApp\t" + method.Name + "\t" + string.Join("\t", Array.ConvertAll(values, f.Invoke)));
        }
    }
}
