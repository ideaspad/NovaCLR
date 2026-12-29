extern alias Twin;

using System;
using System.Collections;
using System.Collections.Generic;
using VarContracts;
using VarDerived;
using Other = Twin::VarContracts;

public class LocalBase
{
    public readonly int V;
    public LocalBase(int v) => V = v;
    public virtual int Read() => V + 1;
}

public sealed class LocalDerived : LocalBase
{
    public LocalDerived(int v) : base(v + 5) { }
    public override int Read() => V + 2;
}

public sealed class LocalSibling : LocalBase
{
    public LocalSibling(int v) : base(v + 9) { }
    public override int Read() => V + 3;
}

public sealed class LocalDog : Mammal
{
    public LocalDog(int code) : base(code + 4) { }
    public override int Tag() => Code + 50;
}

public sealed class LocalDogDiamond : IDiamondProducer<Dog>
{
    private readonly Dog _dog;
    public LocalDogDiamond(int code) => _dog = new Dog(code);
    public Dog Produce() => _dog;
    public int Marker(int x) => x + 111;
    public int LeftCode(int x) => x + 112;
    public int RightCode(int x) => x + 113;
    public int DiamondCode(int x) => x + 114;
}

public sealed class LocalDogBridge : IDiamondBridge<Dog, Animal>
{
    private readonly Dog _dog;
    public LocalDogBridge(int code) => _dog = new Dog(code);
    public Dog Produce() => _dog;
    public int Marker(int x) => x + 211;
    public int Consume(Animal value) => value == null ? 212 : value.Tag() + 213;
    public int BridgeCode(int x) => x + 214;
}

public interface ILocalOut<out T>
{
    T Get();
}

public interface ILocalIn<in T>
{
    int Put(T item);
}

public interface ILocalInv<T>
{
    T Keep(T item);
}

public sealed class LocalDerivedOut : ILocalOut<LocalDerived>
{
    private readonly LocalDerived _item;
    public LocalDerivedOut(int v) => _item = new LocalDerived(v);
    public LocalDerived Get() => _item;
}

public sealed class LocalBaseIn : ILocalIn<LocalBase>
{
    public int Put(LocalBase item) => item == null ? -1 : item.Read();
}

public sealed class LocalDerivedInv : ILocalInv<LocalDerived>
{
    public LocalDerived Keep(LocalDerived item) => item;
}

public sealed class LocalIntOut : ILocalOut<int>
{
    public int Get() => 42;
}

public sealed class DogReadOnlyList : IReadOnlyList<Dog>
{
    private readonly Dog _a;
    public DogReadOnlyList(int code) => _a = new Dog(code);
    public Dog this[int index] => index == 0 ? _a : throw new IndexOutOfRangeException();
    public int Count => 1;
    public IEnumerator<Dog> GetEnumerator() => throw new NotImplementedException();
    IEnumerator IEnumerable.GetEnumerator() => throw new NotImplementedException();
}

public sealed class DogMutableList : IList<Dog>
{
    private Dog _a;
    public DogMutableList(int code) => _a = new Dog(code);
    public Dog this[int index] { get => _a; set => _a = value; }
    public int Count => 1;
    public bool IsReadOnly => false;
    public void Add(Dog item) => _a = item;
    public void Clear() => _a = null;
    public bool Contains(Dog item) => item == _a;
    public void CopyTo(Dog[] array, int arrayIndex) => array[arrayIndex] = _a;
    public IEnumerator<Dog> GetEnumerator() => throw new NotImplementedException();
    public int IndexOf(Dog item) => item == _a ? 0 : -1;
    public void Insert(int index, Dog item) => _a = item;
    public bool Remove(Dog item) => false;
    public void RemoveAt(int index) { }
    IEnumerator IEnumerable.GetEnumerator() => throw new NotImplementedException();
}

public sealed class AnimalComparer : IComparer<Animal>
{
    public int Compare(Animal x, Animal y)
    {
        int a = x == null ? -1 : x.Tag();
        int b = y == null ? -1 : y.Tag();
        return a - b;
    }
}

public sealed class IntReadOnlyList : IReadOnlyList<int>
{
    public int this[int index] => 99;
    public int Count => 1;
    public IEnumerator<int> GetEnumerator() => throw new NotImplementedException();
    IEnumerator IEnumerable.GetEnumerator() => throw new NotImplementedException();
}

public sealed class IntComparerImpl : IComparer<int>
{
    public int Compare(int x, int y) => x - y;
}

public sealed class GenericHolder<T>
{
    public T Value;
}

public static class VarianceCheckApp
{
    private static int Bit(bool v, int shift) => v ? (1 << shift) : 0;

    public static int CustomCovariantCrossAssembly(int x)
    {
        object remoteDiamond = new DogDiamond(x);
        object localDiamond = new LocalDogDiamond(x);
        object remoteProd = new DogProducer(x);
        int bits = 0;
        bits |= Bit(remoteDiamond is IProducer<Dog>, 0);
        bits |= Bit(remoteDiamond is IProducer<Mammal>, 1);
        bits |= Bit(remoteDiamond is IProducer<Animal>, 2);
        bits |= Bit(remoteDiamond is IProducer<object>, 3);
        bits |= Bit(remoteDiamond is ILeftProducer<Animal>, 4);
        bits |= Bit(remoteDiamond is IRightProducer<Mammal>, 5);
        bits |= Bit(remoteDiamond is IDiamondProducer<Animal>, 6);
        bits |= Bit(remoteDiamond is IProducer<Cat>, 7);
        bits |= Bit(remoteDiamond is IProducer<string>, 8);
        bits |= Bit(remoteDiamond is IProducer<int>, 9);
        bits |= Bit(remoteDiamond is Other.IProducer<Animal>, 10);
        bits |= Bit(localDiamond is IDiamondProducer<Animal>, 11);
        bits |= Bit(localDiamond is IProducer<Animal>, 12);

        var asRemoteAnimal = (IProducer<Animal>)remoteDiamond;
        var asRemoteDiamond = (IDiamondProducer<Animal>)remoteDiamond;
        var asLocalAnimal = (IProducer<Animal>)localDiamond;
        var asLocalDiamond = (IDiamondProducer<Animal>)localDiamond;
        var asProdAnimal = (IProducer<Animal>)remoteProd;
        int castErr = 0;
        try { _ = (IProducer<Cat>)remoteDiamond; return -991; } catch (InvalidCastException) { castErr += 1000; }
        try { _ = (Other.IProducer<Animal>)remoteDiamond; return -992; } catch (InvalidCastException) { castErr += 2000; }
        return bits + asRemoteAnimal.Marker(x) + asRemoteDiamond.DiamondCode(x)
            + asLocalAnimal.Marker(x) + asLocalDiamond.DiamondCode(x) + asProdAnimal.Marker(x)
            + ((LocalDogDiamond)localDiamond).Produce().Tag() + castErr;
    }

    public static int CustomContravariantAndDiamond(int x)
    {
        object sinkObj = new AnimalSink(x);
        object bridgeObj = new LocalDogBridge(x);
        object strBridge = new StringBridge("ok");
        int bits = 0;
        bits |= Bit(sinkObj is IConsumer<Animal>, 0);
        bits |= Bit(sinkObj is IConsumer<Mammal>, 1);
        bits |= Bit(sinkObj is IConsumer<Dog>, 2);
        bits |= Bit(sinkObj is IConsumer<Cat>, 3);
        bits |= Bit(sinkObj is IConsumer<object>, 4);
        bits |= Bit(sinkObj is IConsumer<string>, 5);
        bits |= Bit(sinkObj is Other.IConsumer<Dog>, 6);

        bits |= Bit(bridgeObj is IDiamondBridge<Dog, Animal>, 7);
        bits |= Bit(bridgeObj is IDiamondBridge<Animal, Dog>, 8);
        bits |= Bit(bridgeObj is IDiamondBridge<Mammal, Cat>, 9);
        bits |= Bit(bridgeObj is IDiamondBridge<object, Dog>, 10);
        bits |= Bit(bridgeObj is IProducer<Animal>, 11);
        bits |= Bit(bridgeObj is IConsumer<Dog>, 12);
        bits |= Bit(bridgeObj is IDiamondBridge<Dog, object>, 13);
        bits |= Bit(bridgeObj is IDiamondBridge<Cat, Dog>, 14);
        bits |= Bit(strBridge is IDiamondBridge<object, string>, 15);
        bits |= Bit(strBridge is IProducer<object>, 16);
        bits |= Bit(strBridge is IConsumer<string>, 17);

        var sink = (IConsumer<Dog>)sinkObj;
        var bridge = (IDiamondBridge<Animal, Dog>)bridgeObj;
        var sb = (IDiamondBridge<object, string>)strBridge;
        int castErr = 0;
        try { _ = (IConsumer<object>)sinkObj; return -993; } catch (InvalidCastException) { castErr += 1000; }
        try { _ = (IDiamondBridge<Cat, Dog>)bridgeObj; return -994; } catch (InvalidCastException) { castErr += 2000; }
        return bits + sink.Consume(new Dog(x)) + bridge.Consume(new Dog(x + 1)) + bridge.BridgeCode(x)
            + sb.Consume("item") + sb.BridgeCode(x) + castErr;
    }

    public static int LocalVarianceAndInvariance(int x)
    {
        object oOut = new LocalDerivedOut(x);
        object oIn = new LocalBaseIn();
        object oInv = new LocalDerivedInv();
        object oIntOut = new LocalIntOut();
        object oImpInv = new InvariantDog();
        object oImpInt = new IntProducer(x);

        int bits = 0;
        bits |= Bit(oOut is ILocalOut<LocalDerived>, 0);
        bits |= Bit(oOut is ILocalOut<LocalBase>, 1);
        bits |= Bit(oOut is ILocalOut<object>, 2);
        bits |= Bit(oOut is ILocalOut<LocalSibling>, 3);
        bits |= Bit(oIn is ILocalIn<LocalBase>, 4);
        bits |= Bit(oIn is ILocalIn<LocalDerived>, 5);
        bits |= Bit(oIn is ILocalIn<LocalSibling>, 6);
        bits |= Bit(oIn is ILocalIn<object>, 7);
        bits |= Bit(oInv is ILocalInv<LocalDerived>, 8);
        bits |= Bit(oInv is ILocalInv<LocalBase>, 9);
        bits |= Bit(oInv is ILocalInv<object>, 10);
        bits |= Bit(oIntOut is ILocalOut<int>, 11);
        bits |= Bit(oIntOut is ILocalOut<object>, 12);
        bits |= Bit(oImpInv is IInvariant<Dog>, 13);
        bits |= Bit(oImpInv is IInvariant<Animal>, 14);
        bits |= Bit(oImpInv is IInvariant<object>, 15);
        bits |= Bit(oImpInt is IProducer<int>, 16);
        bits |= Bit(oImpInt is IProducer<object>, 17);
        bits |= Bit(oImpInt is IProducer<uint>, 18);

        int castErr = 0;
        try { _ = (ILocalOut<LocalSibling>)oOut; return -981; } catch (InvalidCastException) { castErr += 100; }
        try { _ = (ILocalIn<object>)oIn; return -982; } catch (InvalidCastException) { castErr += 200; }
        try { _ = (ILocalInv<LocalBase>)oInv; return -983; } catch (InvalidCastException) { castErr += 300; }
        try { _ = (ILocalOut<object>)oIntOut; return -984; } catch (InvalidCastException) { castErr += 400; }
        try { _ = (IInvariant<Animal>)oImpInv; return -985; } catch (InvalidCastException) { castErr += 500; }
        try { _ = (IProducer<object>)oImpInt; return -986; } catch (InvalidCastException) { castErr += 600; }
        return bits + castErr + (((IProducer<int>)oImpInt).Produce() & 0xff);
    }

    public static int BclGenericInterfaceVariance(int x)
    {
        object roDogs = new DogReadOnlyList(x);
        object mutDogs = new DogMutableList(x);
        object cmp = new AnimalComparer();
        object roInts = new IntReadOnlyList();
        object cmpInt = new IntComparerImpl();

        int bits = 0;
        bits |= Bit(roDogs is IReadOnlyList<Dog>, 0);
        bits |= Bit(roDogs is IReadOnlyList<Mammal>, 1);
        bits |= Bit(roDogs is IReadOnlyList<Animal>, 2);
        bits |= Bit(roDogs is IReadOnlyList<object>, 3);
        bits |= Bit(roDogs is IReadOnlyCollection<Animal>, 4);
        bits |= Bit(roDogs is IEnumerable<Animal>, 5);
        bits |= Bit(roDogs is IEnumerable<object>, 6);
        bits |= Bit(roDogs is IReadOnlyList<Cat>, 7);
        bits |= Bit(roDogs is IList<Animal>, 8);

        bits |= Bit(mutDogs is IList<Dog>, 9);
        bits |= Bit(mutDogs is ICollection<Dog>, 10);
        bits |= Bit(mutDogs is IEnumerable<Dog>, 11);
        bits |= Bit(mutDogs is IEnumerable<Animal>, 12);
        bits |= Bit(mutDogs is IEnumerable<object>, 13);
        bits |= Bit(mutDogs is IList<Animal>, 14);
        bits |= Bit(mutDogs is ICollection<Animal>, 15);
        bits |= Bit(mutDogs is IReadOnlyList<Animal>, 16);

        bits |= Bit(cmp is IComparer<Animal>, 17);
        bits |= Bit(cmp is IComparer<Mammal>, 18);
        bits |= Bit(cmp is IComparer<Dog>, 19);
        bits |= Bit(cmp is IComparer<Cat>, 20);
        bits |= Bit(cmp is IComparer<object>, 21);

        bits |= Bit(roInts is IReadOnlyList<int>, 22);
        bits |= Bit(roInts is IReadOnlyList<object>, 23);
        bits |= Bit(roInts is IEnumerable<object>, 24);
        bits |= Bit(cmpInt is IComparer<int>, 25);
        bits |= Bit(cmpInt is IComparer<object>, 26);

        var okRo = (IReadOnlyList<Animal>)roDogs;
        var okEnum = (IEnumerable<Animal>)mutDogs;
        var okCmp = (IComparer<Dog>)cmp;
        int castErr = 0;
        try { _ = (IReadOnlyList<Cat>)roDogs; return -971; } catch (InvalidCastException) { castErr += 10; }
        try { _ = (IList<Animal>)mutDogs; return -972; } catch (InvalidCastException) { castErr += 20; }
        try { _ = (IComparer<object>)cmp; return -973; } catch (InvalidCastException) { castErr += 30; }
        try { _ = (IReadOnlyList<object>)roInts; return -974; } catch (InvalidCastException) { castErr += 40; }
        return bits + castErr + (okRo != null ? 1 : 0) + (okEnum != null ? 2 : 0) + (okCmp != null ? 4 : 0);
    }

    public static int ArrayCovarianceIsInstAndCast(int x)
    {
        object localArr = new LocalDerived[] { new LocalDerived(x) };
        object dogArr = new Dog[] { new Dog(x) };
        object localDogArr = new LocalDog[] { new LocalDog(x) };
        object strArr = new string[] { "hi" };
        object intArr = new int[] { x };
        object animalArr = new Animal[] { new Dog(x) };

        int bits = 0;
        bits |= Bit(localArr is LocalDerived[], 0);
        bits |= Bit(localArr is LocalBase[], 1);
        bits |= Bit(localArr is object[], 2);
        bits |= Bit(localArr is LocalSibling[], 3);
        bits |= Bit(localArr is IReadOnlyList<LocalBase>, 4);
        bits |= Bit(localArr is IReadOnlyCollection<LocalBase>, 5);
        bits |= Bit(localArr is IEnumerable<LocalBase>, 6);
        bits |= Bit(localArr is IReadOnlyList<object>, 7);
        bits |= Bit(localArr is IReadOnlyList<LocalSibling>, 8);

        bits |= Bit(dogArr is Animal[], 9);
        bits |= Bit(dogArr is Mammal[], 10);
        bits |= Bit(dogArr is object[], 11);
        bits |= Bit(dogArr is Cat[], 12);
        bits |= Bit(dogArr is IReadOnlyList<Animal>, 13);
        bits |= Bit(dogArr is IReadOnlyCollection<Animal>, 14);
        bits |= Bit(dogArr is IEnumerable<Animal>, 15);
        bits |= Bit(dogArr is IList<Animal>, 16);
        bits |= Bit(dogArr is IReadOnlyList<Cat>, 17);

        bits |= Bit(localDogArr is Mammal[], 18);
        bits |= Bit(localDogArr is Animal[], 19);
        bits |= Bit(localDogArr is IReadOnlyList<Animal>, 20);
        bits |= Bit(localDogArr is Dog[], 21);

        bits |= Bit(strArr is object[], 22);
        bits |= Bit(strArr is IReadOnlyList<object>, 23);
        bits |= Bit(strArr is IEnumerable<object>, 24);
        bits |= Bit(strArr is Animal[], 25);

        bits |= Bit(intArr is int[], 26);
        bits |= Bit(intArr is object[], 27);
        bits |= Bit(intArr is IReadOnlyList<int>, 28);
        bits |= Bit(intArr is IReadOnlyList<object>, 29);
        bits |= Bit(intArr is IEnumerable<object>, 30);
        bits |= Bit(animalArr is Dog[], 31);

        int casts = 0;
        var asBase = (LocalBase[])localArr;
        var asAnimals = (Animal[])dogArr;
        var asRo = (IReadOnlyList<Animal>)dogArr;
        var asObj = (object[])strArr;
        casts += asBase[0].Read() + asAnimals[0].Tag() + (asRo != null ? 1 : 0) + ((string)asObj[0]).Length;
        try { _ = (Dog[])animalArr; return -961; } catch (InvalidCastException) { casts += 100; }
        try { _ = (object[])intArr; return -962; } catch (InvalidCastException) { casts += 200; }
        try { _ = (IReadOnlyList<object>)intArr; return -963; } catch (InvalidCastException) { casts += 300; }
        try { _ = (IReadOnlyList<Cat>)dogArr; return -964; } catch (InvalidCastException) { casts += 400; }
        return bits ^ casts;
    }

    public static int CovariantArrayStelemRefMismatch(int x)
    {
        int score = 0;

        // 1. Local class array covariance: LocalDerived[] viewed as LocalBase[] and object[]
        var ld = new LocalDerived(x);
        LocalBase[] lbArr = new LocalDerived[2];
        lbArr[0] = ld;
        lbArr[1] = null;
        try
        {
            lbArr[0] = new LocalSibling(x + 1);
            return -101;
        }
        catch (ArrayTypeMismatchException)
        {
            score += 1;
        }
        GC.Collect();
        if (!ReferenceEquals(lbArr[0], ld) || lbArr[1] != null) return -102;

        object[] objFromLocal = lbArr;
        try
        {
            objFromLocal[0] = "not-a-derived";
            return -103;
        }
        catch (ArrayTypeMismatchException)
        {
            score += 2;
        }
        if (!ReferenceEquals(lbArr[0], ld)) return -104;

        // 2. Cross-assembly array covariance: Dog[] viewed as Animal[] and object[]
        var dog = new Dog(x);
        Animal[] animArr = new Dog[2];
        animArr[0] = dog;
        try
        {
            animArr[0] = new Cat(x + 2);
            return -201;
        }
        catch (ArrayTypeMismatchException)
        {
            score += 4;
        }
        GC.Collect();
        if (!ReferenceEquals(animArr[0], dog)) return -202;

        // 3. Cross-assembly local derived class: LocalDog[] viewed as Animal[]
        var ldog = new LocalDog(x);
        Animal[] ldogAnim = new LocalDog[2];
        ldogAnim[0] = ldog;
        try
        {
            ldogAnim[0] = new Dog(x + 3);
            return -301;
        }
        catch (ArrayTypeMismatchException)
        {
            score += 8;
        }
        if (!ReferenceEquals(ldogAnim[0], ldog)) return -302;

        // 4. string[] viewed as object[]
        object[] strObj = new string[] { "alpha", "beta" };
        strObj[1] = "gamma";
        try
        {
            strObj[0] = new object();
            return -401;
        }
        catch (ArrayTypeMismatchException)
        {
            score += 16;
        }
        if ((string)strObj[0] != "alpha" || (string)strObj[1] != "gamma") return -402;

        return score * 100 + ld.Read() + dog.Tag() + ldog.Tag();
    }

    private static int CheckPair(Type target, Type source, bool expected, int bit)
    {
        bool from = target.IsAssignableFrom(source);
        bool to = source.IsAssignableTo(target);
        if (from != expected || to != expected) return -10000 - bit;
        return expected ? (1 << (bit & 30)) : 0;
    }

    public static int TypeAssignableCustomInterfaces(int x)
    {
        int acc = 0;
        int r;
        if ((r = CheckPair(typeof(IProducer<Animal>), typeof(IProducer<Dog>), true, 0)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IProducer<Animal>), typeof(DogDiamond), true, 1)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IProducer<object>), typeof(IDiamondProducer<Dog>), true, 2)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(ILeftProducer<Mammal>), typeof(DogDiamond), true, 3)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IProducer<Cat>), typeof(DogDiamond), false, 4)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IProducer<object>), typeof(IProducer<int>), false, 5)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IProducer<object>), typeof(IntProducer), false, 6)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IProducer<int>), typeof(IntProducer), true, 7)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(Other.IProducer<Animal>), typeof(DogDiamond), false, 8)) < 0) return r; acc ^= r;

        if ((r = CheckPair(typeof(IConsumer<Dog>), typeof(IConsumer<Animal>), true, 9)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IConsumer<Dog>), typeof(AnimalSink), true, 10)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IConsumer<object>), typeof(IConsumer<Animal>), false, 11)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IDiamondBridge<Animal, Dog>), typeof(IDiamondBridge<Dog, Animal>), true, 12)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IDiamondBridge<Animal, Dog>), typeof(LocalDogBridge), true, 13)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IDiamondBridge<Cat, Dog>), typeof(LocalDogBridge), false, 14)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IInvariant<Animal>), typeof(IInvariant<Dog>), false, 15)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IInvariant<Dog>), typeof(InvariantDog), true, 16)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IInvariant<Animal>), typeof(InvariantDog), false, 17)) < 0) return r; acc ^= r;

        if ((r = CheckPair(typeof(ILocalOut<LocalBase>), typeof(ILocalOut<LocalDerived>), true, 18)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(ILocalOut<LocalBase>), typeof(LocalDerivedOut), true, 19)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(ILocalOut<object>), typeof(LocalIntOut), false, 20)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(ILocalIn<LocalDerived>), typeof(LocalBaseIn), true, 21)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(ILocalInv<LocalBase>), typeof(LocalDerivedInv), false, 22)) < 0) return r; acc ^= r;

        // Null checks
        if (typeof(Animal).IsAssignableFrom(null) || typeof(Animal).IsAssignableTo(null)) return -999;
        return acc ^ x;
    }

    public static int TypeAssignableBclAndArrays(int x)
    {
        int acc = 0;
        int r;
        if ((r = CheckPair(typeof(IReadOnlyList<Animal>), typeof(IReadOnlyList<Dog>), true, 0)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyCollection<Animal>), typeof(IReadOnlyList<Dog>), true, 1)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IEnumerable<Animal>), typeof(IReadOnlyList<Dog>), true, 2)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IEnumerable<Animal>), typeof(IList<Dog>), true, 3)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IList<Animal>), typeof(IList<Dog>), false, 4)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<Animal>), typeof(IList<Dog>), false, 5)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<Animal>), typeof(DogReadOnlyList), true, 6)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IList<Animal>), typeof(DogMutableList), false, 7)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IEnumerable<Animal>), typeof(DogMutableList), true, 8)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IComparer<Dog>), typeof(IComparer<Animal>), true, 9)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IComparer<Dog>), typeof(AnimalComparer), true, 10)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IComparer<object>), typeof(AnimalComparer), false, 11)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<object>), typeof(IReadOnlyList<int>), false, 12)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IEnumerable<object>), typeof(IntReadOnlyList), false, 13)) < 0) return r; acc ^= r;

        // Arrays + array-to-interface covariance
        if ((r = CheckPair(typeof(Animal[]), typeof(Dog[]), true, 14)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(Mammal[]), typeof(LocalDog[]), true, 15)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(LocalBase[]), typeof(LocalDerived[]), true, 16)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(object[]), typeof(Dog[]), true, 17)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(object[]), typeof(string[]), true, 18)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(object[]), typeof(int[]), false, 19)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(Dog[]), typeof(Animal[]), false, 20)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(Cat[]), typeof(Dog[]), false, 21)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<Animal>), typeof(Dog[]), true, 22)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyCollection<Animal>), typeof(Dog[]), true, 23)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IEnumerable<Animal>), typeof(Dog[]), true, 24)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IList<Animal>), typeof(Dog[]), true, 25)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<Animal>), typeof(LocalDog[]), true, 26)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<Cat>), typeof(Dog[]), false, 27)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<object>), typeof(string[]), true, 28)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<object>), typeof(int[]), false, 29)) < 0) return r; acc ^= r;
        if ((r = CheckPair(typeof(IReadOnlyList<int>), typeof(int[]), true, 30)) < 0) return r; acc ^= r;
        return acc ^ x;
    }

    public static int NullAndTwinIsolation(int x)
    {
        object nothing = null;
        int bits = 0;
        bits |= Bit(nothing is IProducer<Animal>, 0);
        bits |= Bit(nothing is IReadOnlyList<Animal>, 1);
        bits |= Bit(nothing is Animal[], 2);
        var c1 = (IProducer<Animal>)nothing;
        var c2 = (IReadOnlyList<Animal>)nothing;
        var c3 = (Animal[])nothing;
        bits |= Bit(c1 == null && c2 == null && c3 == null, 3);

        object twin = new Other.TwinDogProducer(x);
        bits |= Bit(twin is Other.IProducer<Other.Animal>, 4);
        bits |= Bit(twin is IProducer<Animal>, 5);
        bits |= Bit(typeof(Other.IProducer<Other.Animal>).IsAssignableFrom(typeof(Other.TwinDogProducer)), 6);
        bits |= Bit(typeof(IProducer<Animal>).IsAssignableFrom(typeof(Other.TwinDogProducer)), 7);
        int castErr = 0;
        try { _ = (IProducer<Animal>)twin; return -951; } catch (InvalidCastException) { castErr += 100; }
        return bits + castErr + ((Other.IProducer<Other.Animal>)twin).Marker(x);
    }

    public static int RuntimeGetTypeAssignableParity(int x)
    {
        object dog = new Dog(x);
        object dogArr = new Dog[] { (Dog)dog };
        object diamond = new DogDiamond(x);
        object roList = new DogReadOnlyList(x);
        object intArr = new int[] { x };
        int bits = 0;
        bits |= Bit(typeof(Animal).IsAssignableFrom(dog.GetType()), 0);
        bits |= Bit(dog.GetType().IsAssignableTo(typeof(Mammal)), 1);
        bits |= Bit(typeof(Cat).IsAssignableFrom(dog.GetType()), 2);
        bits |= Bit(typeof(Animal[]).IsAssignableFrom(dogArr.GetType()), 3);
        bits |= Bit(typeof(IReadOnlyList<Animal>).IsAssignableFrom(dogArr.GetType()), 4);
        bits |= Bit(typeof(IProducer<Animal>).IsAssignableFrom(diamond.GetType()), 5);
        bits |= Bit(typeof(IReadOnlyList<Animal>).IsAssignableFrom(roList.GetType()), 6);
        bits |= Bit(typeof(object[]).IsAssignableFrom(intArr.GetType()), 7);
        bits |= Bit(typeof(IReadOnlyList<int>).IsAssignableFrom(intArr.GetType()), 8);
        return bits ^ x;
    }
}
