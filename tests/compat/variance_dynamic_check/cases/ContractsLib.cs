using System;

namespace VarContracts
{
    public class Animal
    {
        public readonly int Code;
        public Animal(int code) => Code = code;
        public virtual int Tag() => Code + 10;
    }

    public class Mammal : Animal
    {
        public Mammal(int code) : base(code + 1) { }
        public override int Tag() => Code + 20;
    }

    public sealed class Dog : Mammal
    {
        public Dog(int code) : base(code + 2) { }
        public override int Tag() => Code + 30;
    }

    public sealed class Cat : Mammal
    {
        public Cat(int code) : base(code + 3) { }
        public override int Tag() => Code + 40;
    }

    public interface IProducer<out T>
    {
        T Produce();
        int Marker(int x);
    }

    public interface IConsumer<in T>
    {
        int Consume(T value);
    }

    public interface IInvariant<T>
    {
        T Echo(T value);
        int Marker(int x);
    }

    public sealed class DogProducer : IProducer<Dog>
    {
        private readonly int _code;
        public DogProducer(int code) => _code = code;
        public Dog Produce() => null;
        public int Marker(int x) => x + _code + 11;
    }

    public sealed class AnimalSink : IConsumer<Animal>
    {
        private readonly int _bias;
        public AnimalSink(int bias) => _bias = bias;
        public int Consume(Animal value) => value == null ? _bias - 1 : _bias + value.Tag();
    }

    public sealed class InvariantDog : IInvariant<Dog>
    {
        public Dog Echo(Dog value) => value;
        public int Marker(int x) => x + 301;
    }

#if TWIN
    public sealed class TwinDogProducer : IProducer<Dog>
    {
        private readonly int _code;
        public TwinDogProducer(int code) => _code = code;
        public Dog Produce() => null;
        public int Marker(int x) => x + _code + 701;
    }
#endif
}
