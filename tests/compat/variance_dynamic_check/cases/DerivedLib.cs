using System;
using VarContracts;

namespace VarDerived
{
    public interface ILeftProducer<out T> : IProducer<T>
    {
        int LeftCode(int x);
    }

    public interface IRightProducer<out T> : IProducer<T>
    {
        int RightCode(int x);
    }

    public interface IDiamondProducer<out T> : ILeftProducer<T>, IRightProducer<T>
    {
        int DiamondCode(int x);
    }

    public interface IDiamondBridge<out TOut, in TIn> : IProducer<TOut>, IConsumer<TIn>
    {
        int BridgeCode(int x);
    }

    public sealed class DogDiamond : IDiamondProducer<Dog>
    {
        private readonly int _code;
        public DogDiamond(int code) => _code = code;
        public Dog Produce() => null;
        public int Marker(int x) => x + _code + 101;
        public int LeftCode(int x) => x + 102;
        public int RightCode(int x) => x + 103;
        public int DiamondCode(int x) => x + 104;
    }

    public sealed class StringBridge : IDiamondBridge<string, object>
    {
        private readonly string _text;
        public StringBridge(string text) => _text = text;
        public string Produce() => _text;
        public int Marker(int x) => x + 201;
        public int Consume(object value) => value == null ? 202 : 203;
        public int BridgeCode(int x) => x + 204;
    }

    public sealed class IntProducer : IProducer<int>
    {
        private readonly int _v;
        public IntProducer(int v) => _v = v;
        public int Produce() => _v;
        public int Marker(int x) => x + _v;
    }
}
