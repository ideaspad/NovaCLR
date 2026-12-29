using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace RemoteIndexers
{
    public sealed class RemoteKey { }
    public sealed class RemoteVal { }

    public class RemoteBase
    {
#if EAST
        private const string BaseTag = "ebase";
        private const int BaseSeed = 11;
#else
        private const string BaseTag = "wbase";
        private const int BaseSeed = 29;
#endif
        public virtual int this[int idx, string tag = BaseTag] => idx + tag.Length;

        public int this[short code, [Optional, DefaultParameterValue(BaseSeed)] int extra]
        {
            private get => code + extra;
            set { }
        }

        public int BaseScalar => BaseSeed;
    }

    public sealed class RemoteCatalog : RemoteBase
    {
#if EAST
        private const int Seed = -41;
        private const byte MaskSeed = 0x2A;
        private const string Label = "\u00E9\u4E1C";
        private const bool Flag = true;
#else
        private const int Seed = 173;
        private const byte MaskSeed = 0x55;
        private const string Label = "\u00E9\u897F";
        private const bool Flag = false;
#endif
        public int this[int index, int scale = Seed, string label = Label, bool flag = Flag, object? empty = null]
            => index + scale + label.Length + (flag ? 1 : 0);

        public int this[long wide, int bias = Seed]
        {
            set { }
        }

        internal int this[sbyte priv, byte mask = MaskSeed]
            => priv + mask;

        public int Scalar => Seed;
    }

    public sealed class RemoteExtras
    {
#if EAST
        private const int Seed = -41;
        private const short SmallSeed = -17;
        private const long StampTicks = 638999812345678901L;
        private const decimal Price = -19.25m;
#else
        private const int Seed = 173;
        private const short SmallSeed = 43;
        private const long StampTicks = 639111223344556677L;
        private const decimal Price = 84.75m;
#endif
        public int this[int seq, [Optional, DateTimeConstant(StampTicks)] DateTime when, decimal amount = Price]
            => seq + when.Year + (int)amount;

        public int this[int req, [Optional] int opt, [Optional, DefaultParameterValue(Seed)] object? boxed]
            => req + opt + (boxed is int n ? n : 0);

        public int this[RemoteKey key, int[]? items = null, string[]? names = null]
            => (key != null ? 1 : 0) + (items?.Length ?? 0) + (names?.Length ?? 0);

        public int this[byte slot, RemoteKey? fallback = null]
            => slot + (fallback != null ? 1 : 0);

        public RemoteVal this[ushort code, short delta = SmallSeed]
            => new RemoteVal();
    }

    public sealed class RemoteBox<T>
    {
#if EAST
        private const int BoxOffset = 5;
#else
        private const int BoxOffset = 11;
#endif
        public T this[T key, int offset = BoxOffset] => key;
        public T Plain => default!;
    }

    public sealed class RemoteRefBox
    {
#if EAST
        private const string RefTag = "\u00E9\u4E1C";
#else
        private const string RefTag = "\u00E9\u897F";
#endif
        public int this[in int slot, string tag = RefTag] => slot + tag.Length;
    }
}
