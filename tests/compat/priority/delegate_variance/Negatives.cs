using System;
using Shared;

public static class NegativeCases
{
    private static Animal MakeAnimal() => new Animal(7);
    private static Dog MakeDog() => new Dog(5, 2);
    private static int MakeInt() => 19;
    private static Animal DogToAnimal(Dog d) => d;
    private static bool DogOk(Dog d) => d.Tag > 0;
    private static void TouchDog(Dog d) { _ = d.Bark; }
    private static void HandleDerived(object s, Dog e) { _ = e.Bark; }

    public static int BadFuncDowncast(int x)
    {
        Func<Animal> fa = MakeAnimal;
        Func<Dog> fd = (Func<Dog>)fa;
        return fd().Speak(x);
    }

    public static int BadActionUpcast(int x)
    {
        Action<Dog> ad = TouchDog;
        Action<Animal> aa = (Action<Animal>)ad;
        aa(new Animal(x));
        return 1;
    }

    public static int BadValueTypeVariance(int x)
    {
        Func<int> fi = MakeInt;
        Func<object> fo = (Func<object>)(object)fi;
        return fo() != null ? x : 0;
    }

    public static int BadCrossFamilyConverter(int x)
    {
        Func<Dog, Animal> f = DogToAnimal;
        Converter<Dog, Animal> c = (Converter<Dog, Animal>)(object)f;
        return c(new Dog(x, 1)).Speak(1);
    }

    public static int BadCrossFamilyPredicate(int x)
    {
        Predicate<Dog> p = DogOk;
        Func<Dog, bool> fb = (Func<Dog, bool>)(object)p;
        return fb(new Dog(x, 1)) ? 1 : 0;
    }

    public static int BadInvariantEventHandler(int x)
    {
        EventHandler<Dog> eh = HandleDerived;
        EventHandler<Animal> eb = (EventHandler<Animal>)(object)eh;
        eb(null, new Animal(x));
        return 1;
    }

    public static int BadMethodGroup(int x)
    {
        Func<Dog> fd = MakeDog;
        Func<Animal> fa = MakeAnimal;
        return unchecked(fd().Speak(x) ^ fa().Speak(x));
    }

    public static int Recover(int x) => x ^ 0x4E4E;
}
