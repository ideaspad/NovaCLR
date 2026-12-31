extern alias platform;
using RealArray = platform::System.Array;
using System;

namespace K09
{
    public sealed class Record { public int Number; }
    public struct Inner { public Record First; }
    public struct Envelope
    {
        public Inner Holder;
        public Record Second;
        public int Tag;
    }

    public static class Inputs
    {
        public static int Nested(int x)
        {
            var first = new Record { Number = x };
            var second = new Record { Number = 9 };
            var packet = new Envelope { Holder = new Inner { First = first }, Second = second, Tag = 7 };
            var data = new Envelope[6];
            RealArray.Fill(data, packet, 2, 3);
            packet.Holder.First = null;
            data[2].Holder.First.Number++;
            data[3].Second.Number += 5;
            GC.Collect();
            if (data[1].Holder.First != null || data[5].Second != null || data[0].Tag != 0)
                return -101;
            if (data[2].Tag != 7 || data[3].Tag != 7 || data[4].Tag != 7 ||
                data[2].Holder.First != data[3].Holder.First ||
                data[4].Holder.First != data[3].Holder.First ||
                data[2].Second != data[3].Second || data[3].Second != data[4].Second)
                return -102;
            return data[4].Holder.First.Number + data[2].Second.Number;
        }

        public static int AtEnd(int x)
        {
            var data = new Envelope[2];
            data[1].Tag = x;
            RealArray.Fill(data, new Envelope { Tag = 90 }, 2, 0);
            return data[1].Tag + data[0].Tag;
        }

        public static int Empty(int x)
        {
            var data = new Envelope[0];
            RealArray.Fill(data, new Envelope { Tag = x }, 0, 0);
            return x + data.Length;
        }

        public static int Zero(int x)
        {
            var data = new Envelope[2];
            data[1].Tag = x;
            var value = new Envelope { Tag = 90 };
            RealArray.Fill(data, value, 2, 0);
            RealArray.Fill(new Envelope[0], value, 0, 0);
            return data[1].Tag + data[0].Tag;
        }

        public static int BadStart(int start)
        {
            var data = new Envelope[2];
            data[1].Tag = 3;
            try { RealArray.Fill(data, new Envelope { Tag = 90 }, start, 0); }
            catch (ArgumentOutOfRangeException) { return 11 + data[1].Tag + data[0].Tag; }
            return -103;
        }

        public static int BadCount(int count)
        {
            var data = new Envelope[2];
            data[1].Tag = 5;
            try { RealArray.Fill(data, new Envelope { Tag = 91 }, 1, count); }
            catch (ArgumentOutOfRangeException) { return 20 + data[1].Tag + data[0].Tag; }
            return -104;
        }

        public static int Covariant(int x)
        {
            var data = new Record[4];
            object[] view = data;
            RealArray.Fill<object>(view, new Record { Number = x }, 1, 2);
            GC.Collect();
            if (data[0] != null || data[3] != null || data[1] != data[2]) return -105;
            data[1].Number += 3;
            return data[2].Number;
        }

        public static int Exact(int x)
        {
            object[] data = new object[4];
            var item = new Record { Number = x };
            RealArray.Fill<object>(data, item, 1, 2);
            GC.Collect();
            return data[0] == null && data[3] == null && data[1] == item && data[2] == item
                ? item.Number + 4 : -109;
        }

        public static int Mismatch(int x)
        {
            var data = new Record[3];
            data[1] = new Record { Number = x };
            object[] view = data;
            try { RealArray.Fill<object>(view, new object(), 1, 2); }
            catch (ArrayTypeMismatchException)
            {
                if (data[0] != null || data[2] != null) return -106;
                return data[1].Number + 5;
            }
            return -107;
        }

        public static int Shadow(int x)
        {
            var data = new Record[4];
#pragma warning disable CS0436
            System.Array.Fill(data, new Record { Number = x }, 1, 2);
#pragma warning restore CS0436
            if (data[0] != null || data[1] != null || data[3] != null) return -108;
            return data[2].Number - 3;
        }
    }
}

// An ordinary user method with the same namespace, name, arity and parameter shape.
// It intentionally only writes the last requested slot.
namespace System
{
    public static class Array
    {
        public static void Fill<T>(T[] data, T value, int start, int count)
        {
            data[start + count - 1] = value;
        }
    }
}
