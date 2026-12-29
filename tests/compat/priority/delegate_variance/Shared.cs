using System;

namespace Shared;

public interface IAnimal
{
    int Speak(int x);
}

public class Animal : IAnimal
{
    public int Tag;
    public Animal(int tag) => Tag = tag;
    public virtual int Speak(int x) => unchecked(Tag * 3 + x);
}

public class Dog : Animal
{
    public int Bark;
    public Dog(int tag, int bark) : base(tag) => Bark = bark;
    public override int Speak(int x) => unchecked(Tag * 7 + Bark * 5 + x);
}

public sealed class Husky : Dog
{
    public Husky(int tag, int bark) : base(tag, bark) { }
    public override int Speak(int x) => unchecked(Tag * 11 + Bark * 13 + x);
}

public static class VarianceOps
{
    public static int RunFunc(Func<Animal> f, int x) => f().Speak(x);
    public static Func<Animal> PassFunc(Func<Animal> f) => f;
    public static Func<IAnimal> AsInterfaceFunc(Func<Animal> f) => f;
    public static int RunFunc2(Func<Dog, Dog, Animal> f, Dog a, Dog b, int x) => f(a, b).Speak(x);
    public static int RunFuncBool(Func<Dog, bool> f, Dog d) => f(d) ? 1 : 0;
    public static void RunAction(Action<Dog> a, Dog d) => a(d);
    public static void RunAction3(Action<string, Dog, Dog> a, string s, Dog d1, Dog d2) => a(s, d1, d2);
    public static int RunConverter(Converter<Dog, Animal> c, Dog d, int x) => c(d).Speak(x);
    public static int RunComparison(Comparison<Dog> cmp, Dog a, Dog b) => cmp(a, b);
    public static int RunPredicate(Predicate<Dog> pred, Dog d) => pred(d) ? 1 : 0;
    public static Func<Animal> CombineFuncs(Func<Animal> a, Func<Animal> b) => a + b;
    public static Func<Animal> RemoveFuncs(Func<Animal> a, Func<Animal> b) => a - b;
    public static Action<Dog> CombineActions(Action<Dog> a, Action<Dog> b) => a + b;
    public static Action<Dog> RemoveActions(Action<Dog> a, Action<Dog> b) => a - b;
}

public class BaseEventHub
{
    public event Action<int> OnBase;
    public void FireBase(int x) => OnBase?.Invoke(x);
    public void ClearBase() => OnBase = null;
}

public sealed class EventHub : BaseEventHub
{
    public event Action<int> OnInt;
    public event Action<Dog> OnDog;
    public event Func<int, int> OnCompute;
    public event Func<Dog, Animal> OnTransform;
    public static event Action<int> OnGlobal;

    private Action<int> _custom;
    public int CustomAddCount;
    public int CustomRemoveCount;

    public event Action<int> OnCustom
    {
        add
        {
            CustomAddCount++;
            _custom = (Action<int>)Delegate.Combine(_custom, value);
        }
        remove
        {
            CustomRemoveCount++;
            _custom = (Action<int>)Delegate.Remove(_custom, value);
        }
    }

    public void FireInt(int x) => OnInt?.Invoke(x);
    public void FireDog(Dog d) => OnDog?.Invoke(d);
    public int FireCompute(int x) => OnCompute != null ? OnCompute(x) : -1;
    public Animal FireTransform(Dog d) => OnTransform?.Invoke(d);
    public void FireCustom(int x) => _custom?.Invoke(x);
    public void ClearInt() => OnInt = null;
    public void ClearDog() => OnDog = null;
    public void ClearCustom() => _custom = null;
    public static void FireGlobal(int x) => OnGlobal?.Invoke(x);
    public static void ClearGlobal() => OnGlobal = null;
}
