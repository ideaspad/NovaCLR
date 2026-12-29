using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace ExplicitDeps
{
    public sealed class CrossTagBox
    {
        public int Value;
        public string Tag;

        public CrossTagBox(int value, string tag)
        {
            Value = value;
            Tag = tag;
        }
    }

    [StructLayout(LayoutKind.Explicit, Pack = 1, Size = 16)]
    public struct CrossUnion
    {
        [FieldOffset(0)] public long Whole;
        [FieldOffset(0)] public double AsDouble;
        [FieldOffset(0)]
#if HIDDEN
        internal int Lo;
#else
        public int Lo;
#endif
        [FieldOffset(4)] public int Hi;
        [FieldOffset(0)] public float LoFloat;
        [FieldOffset(2)] public short Mid;
        [FieldOffset(8)] public uint Extra;
        [FieldOffset(12)] public byte Tail;

        public CrossUnion(int lo, int hi)
        {
            Whole = 0;
            AsDouble = 0;
            LoFloat = 0;
            Mid = 0;
            Extra = 0;
            Tail = 0;
            Lo = lo;
            Hi = hi;
        }

        public int Mix() => unchecked(Lo * 31 + Hi + (int)Extra + Tail);
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct CrossSeqLeaf
    {
        public int Code;
        public string Label;
    }

    [StructLayout(LayoutKind.Explicit, Size = 12)]
    public struct CrossInnerExplicit
    {
        [FieldOffset(0)] public long Bits;
        [FieldOffset(0)] public int Left;
        [FieldOffset(4)] public float RightFloat;
        [FieldOffset(8)] public short Extra;
    }

    [StructLayout(LayoutKind.Explicit, Size = 64)]
    public struct CrossExplicitRefs
    {
        [FieldOffset(0)] public object Any;
        [FieldOffset(8)] public string Text;
        [FieldOffset(16)] public int[] Numbers;
        [FieldOffset(24)] public CrossTagBox Box;
        [FieldOffset(32)] public CrossSeqLeaf Leaf;
        [FieldOffset(48)] public CrossInnerExplicit Inner;
        [FieldOffset(60)] public int Flag;
        [FieldOffset(60)] public short LowFlag;
        [FieldOffset(62)] public byte HighByte;
    }

    [StructLayout(LayoutKind.Explicit, Size = 17)]
    public struct CrossRefOddSize
    {
        [FieldOffset(0)] public object Obj;
        [FieldOffset(8)] public int Tag;
    }

    // Illegal explicit layouts in dependency assembly (loaded lazily only by refusal tests).
    [StructLayout(LayoutKind.Explicit)]
    public struct BadCrossRefOverScalar
    {
        [FieldOffset(0)] public int Scalar;
        [FieldOffset(0)] public object Ref;
    }

    [StructLayout(LayoutKind.Explicit)]
    public struct BadCrossRefOverRef
    {
        [FieldOffset(0)] public string First;
        [FieldOffset(0)] public int[] Second;
    }

    [StructLayout(LayoutKind.Explicit)]
    public struct BadCrossRefMisaligned
    {
        [FieldOffset(4)] public object Misaligned;
    }

    [StructLayout(LayoutKind.Explicit)]
    public struct BadCrossNestedMisaligned
    {
        [FieldOffset(4)] public CrossSeqLeaf Leaf;
    }

    public static class CrossOps
    {
        public static CrossUnion Make(int x) => new CrossUnion(x, unchecked(x ^ 0x55));

        public static int ReadMix(CrossUnion u) => u.Mix();

        public static void Mutate(ref CrossUnion u, int delta)
        {
            u.Lo = unchecked(u.Lo + delta);
            u.Hi = unchecked(u.Hi ^ delta);
            u.Extra = unchecked((uint)(u.Lo ^ u.Hi));
            u.Tail = unchecked((byte)delta);
        }

        public static int SumArray(CrossUnion[] items)
        {
            int acc = 0;
            for (int i = 0; i < items.Length; i++)
                acc = unchecked(acc * 17 + items[i].Mix());
            return acc;
        }

        public static int BoxRoundtrip(CrossUnion u)
        {
            object boxed = u;
            u = default;
            var copy = (CrossUnion)boxed;
            return unchecked(copy.Mix() ^ u.Lo);
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private static CrossExplicitRefs SeedCrossRefs(int x)
        {
            CrossExplicitRefs r = default;
            r.Any = new int[] { x, unchecked(x + 1) };
            r.Text = "deps-kept";
            r.Numbers = new int[] { unchecked(x + 9) };
            r.Box = new CrossTagBox(unchecked(x + 3), "tag");
            r.Leaf.Code = unchecked(x + 5);
            r.Leaf.Label = "leaf";
            r.Inner.Left = unchecked(x ^ 11);
            r.Inner.RightFloat = 2.5f;
            r.Inner.Extra = 7;
            r.Flag = x;
            return r;
        }

        public static int GcSurvive(CrossExplicitRefs seed, int x)
        {
            var r = SeedCrossRefs(x);
            GC.Collect();
            return unchecked(((int[])r.Any)[0] + r.Text.Length + r.Numbers[0] +
                r.Box.Value + r.Box.Tag.Length + r.Leaf.Code + r.Leaf.Label.Length +
                r.Inner.Left + r.Inner.Extra + r.LowFlag + r.HighByte +
                seed.Flag + seed.Inner.Left);
        }
    }
}
