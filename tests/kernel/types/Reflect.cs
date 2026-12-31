using System;
using System.Runtime.CompilerServices;

namespace Reflect;

public sealed class Box<T> {}
public sealed class Cold
{
    static Cold() => Cases.Counter++;
}

public static class Cases
{
    public static int Counter;
    static Type Info<T>() => typeof(T);
    static RuntimeTypeHandle Handle<T>() => Info<T>().TypeHandle;
    public static int Plus(int x) => x + 1;
    public static int Same(int value) => ReferenceEquals(Info<Box<uint>>(), typeof(Box<uint>)) ? value : -1;
    public static int Distinct(int value) => ReferenceEquals(Info<Box<uint>>(), typeof(Box<int>)) ? -1 : value;
    public static int Array(int value) => ReferenceEquals(Info<int[]>(), typeof(uint[])) ? -1 : value;
    public static int Null(int value) => ReferenceEquals(Type.GetTypeFromHandle(default), null) ? value : -1;
    public static int Typed(int value) => Handle<int>().Equals(Handle<int>()) ? value : -1;
    public static int Mismatch(int value) => Handle<int>().Equals(Handle<uint>()) ? -1 : value;
    public static int Identity(int value) => Info<Box<int>>() == typeof(Box<int>) ? value : -1;
    public static int ColdType(int value) => ReferenceEquals(Info<Cold>(), typeof(Cold)) ? value + Counter : -1;
    public static int AfterGc(int value)
    {
        var t = Info<Box<int>>();
        GC.Collect();
        return ReferenceEquals(t, Info<Box<int>>()) ? value : -1;
    }
    public static int Echo(int value)
        => ReferenceEquals(Type.GetTypeFromHandle(Handle<Func<int,int>>()), typeof(Func<int,int>)) ? value : -1;
    public static int AssemblyOf(int value)
        => ReferenceEquals(Info<Box<int>>().Assembly, typeof(Cases).Assembly) ? value : -1;
    public static int AssemblyOfArray(int value)
        => ReferenceEquals(Info<Box<int>[]>().Assembly, typeof(Cases).Assembly) ? value : -1;
    public static int DifferentAssembly(int value)
        => ReferenceEquals(Info<Box<int>>().Assembly, typeof(int).Assembly) ? -1 : value;
    public static int NativeEscape(int value) => Handle<int>().Value == 0 ? -1 : value;
    public static int Query(int value) => typeof(Func<int,int>).GetMethod("Invoke") == null ? -1 : value;
    public static int Factory(int value) => typeof(Cases).GetMethod("Plus")!.CreateDelegate<Func<int,int>>()(value);
    public static int VoidType(int value) => ReferenceEquals(typeof(void), typeof(void)) ? value : -1;
    public static int Probe(int value) => RuntimeFeature.IsSupported("ByRefFields") ? value : -1;
    public static int ProbeStatic(int value) => RuntimeFeature.IsSupported("VirtualStaticsInInterfaces") ? value : -1;
    public static int ProbeUnknown(int value) => RuntimeFeature.IsSupported("UnknownForTest") ? -1 : value;
    public static int ProbeDynamic(int value)
        => RuntimeFeature.IsSupported(value == 0 ? "ByRefFields" : "UnknownForTest") ? 1 : 0;

    private class Parent {}
    private sealed class Child : Parent {}
    private sealed class Impostor
    {
        public new Type GetType() => typeof(int);
    }

    static Type Inspect(object target) => target.GetType();
    public static int Derived(int value)
    {
        Parent target = value < 0 ? new Child() : new Parent();
        return Inspect(target) == (value < 0 ? typeof(Child) : typeof(Parent)) ? value : -1;
    }
    public static int Boxed(int value) => ReferenceEquals(Inspect(value), typeof(int)) ? value : -1;
    public static int Text(int value) => ReferenceEquals(Inspect("plain"), typeof(string)) ? value : -1;
    public static int Vector(int value)
        => ReferenceEquals(Inspect(new Box<uint>[2]), typeof(Box<uint>[])) ? value : -1;
    public static int Closed(int value)
    {
        var first = Inspect(new Box<uint>());
        GC.Collect();
        return ReferenceEquals(first, Inspect(new Box<uint>())) &&
               !ReferenceEquals(first, Inspect(new Box<int>())) ? value : -1;
    }
    public static int Owner(int value)
        => ReferenceEquals(Inspect(new Box<int>()).Assembly, Inspect(new Box<uint>()).Assembly) ? value : -1;
    public static int Shadow(int value)
        => ReferenceEquals(new Impostor().GetType(), typeof(int)) ? value : -1;
    public static int Absent(int value)
    {
        try { Inspect(null); }
        catch (NullReferenceException) { return value; }
        return -1;
    }
    public static int Fresh(int value)
        => ReferenceEquals(Inspect(new Box<int>()), typeof(Box<int>)) ? value : -1;
}
