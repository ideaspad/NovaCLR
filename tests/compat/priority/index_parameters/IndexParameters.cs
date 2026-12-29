extern alias West;
using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using EastBase = RemoteIndexers.RemoteBase;
using EastCat = RemoteIndexers.RemoteCatalog;
using EastExt = RemoteIndexers.RemoteExtras;
using EastKey = RemoteIndexers.RemoteKey;
using EastVal = RemoteIndexers.RemoteVal;
using EastBoxInt = RemoteIndexers.RemoteBox<int>;
using EastBoxStr = RemoteIndexers.RemoteBox<string>;
using EastRefBox = RemoteIndexers.RemoteRefBox;
using WestCat = West::RemoteIndexers.RemoteCatalog;
using WestExt = West::RemoteIndexers.RemoteExtras;
using WestKey = West::RemoteIndexers.RemoteKey;
using WestBoxInt = West::RemoteIndexers.RemoteBox<int>;

public sealed class LocalKey { }
public sealed class LocalVal { }
public enum LocalMode : int { Alpha = 9, Beta = 44 }
public enum NarrowMode : byte { Low = 3, High = 7 }

public class LocalBase
{
    public virtual int this[int idx, string tag = "lbase"] => idx + tag.Length;

    public int this[short code, [Optional, DefaultParameterValue(13)] int extra]
    {
        private get => code + extra;
        set { }
    }
}

public sealed class LocalCatalog : LocalBase
{
    public override int this[int idx, string tag = "lover"] => idx + tag.Length;

    public int this[int index, int scale = 83, string label = "loc", bool flag = false, object? empty = null]
        => index + scale + label.Length + (flag ? 1 : 0);

    public int this[string key] => key.Length;

    public int this[long wide, long bias = 99L]
    {
        set { }
    }

    internal int this[sbyte priv, byte mask = 0x33]
        => priv + mask;

    public int Scalar => 1;
}

public sealed class LocalExtras
{
    public int this[int seq, [Optional, DateTimeConstant(638800112233445566L)] DateTime when, decimal amount = 12.5m]
        => seq + when.Year + (int)amount;

    public int this[LocalKey key, int[]? items = null, string[]? names = null]
        => (key != null ? 1 : 0) + (items?.Length ?? 0) + (names?.Length ?? 0);

    public int this[byte slot, LocalKey? fallback = null]
        => slot + (fallback != null ? 1 : 0);

    public LocalVal this[ushort code, short delta = -23]
        => new LocalVal();

    public int this[int tag, LocalMode mode = LocalMode.Beta]
        => tag + (int)mode;

    public int this[uint tag, NarrowMode mode = NarrowMode.High]
        => (int)tag + (int)mode;
}

public sealed class LocalDerivedFromEast : EastBase
{
    public override int this[int idx, string tag = "lfrome"] => idx + tag.Length;
}

public sealed class LocalBox<T>
{
    public T this[T key, int offset = 9] => key;
    public T Plain => default!;
}

public sealed class LocalRefBox
{
    public int this[in int slot, string tag = "lref"] => slot + tag.Length;
}

public static class IndexParameters
{
    public static int LocalMulti(int x)
    {
        var p = typeof(LocalCatalog).GetProperty("Item",
            new[] { typeof(int), typeof(int), typeof(string), typeof(bool), typeof(object) })!;
        var ps = p.GetIndexParameters();
        var gp = p.GetGetMethod(true)!.GetParameters();
        int f = ps.Length == 5 &&
                ps[0].Name == "index" && ps[0].Position == 0 && ps[0].ParameterType == typeof(int) &&
                !ps[0].HasDefaultValue && !ps[0].IsOptional && !ps[0].IsIn && !ps[0].IsOut && !ps[0].IsRetval && !ps[0].IsLcid &&
                ps[0].Attributes == ParameterAttributes.None &&
                ps[0].MetadataToken != 0x08000000 && ps[0].MetadataToken == gp[0].MetadataToken ? 1 : 0;
        if (ps[1].Name == "scale" && ps[1].Position == 1 && ps[1].ParameterType == typeof(int) &&
            ps[1].IsOptional && ps[1].HasDefaultValue && (int)ps[1].DefaultValue! == 83 && (int)ps[1].RawDefaultValue! == 83 &&
            ps[1].Attributes == (ParameterAttributes.Optional | ParameterAttributes.HasDefault) &&
            ps[1].MetadataToken == gp[1].MetadataToken)
            f |= 2;
        if (ps[2].Name == "label" && ps[2].Position == 2 && ps[2].ParameterType == typeof(string) &&
            (string)ps[2].DefaultValue! == "loc" && (string)ps[2].RawDefaultValue! == "loc" &&
            ps[3].Name == "flag" && ps[3].Position == 3 && ps[3].ParameterType == typeof(bool) &&
            !(bool)ps[3].DefaultValue! && !(bool)ps[3].RawDefaultValue!)
            f |= 4;
        if (ps[4].Name == "empty" && ps[4].Position == 4 && ps[4].ParameterType == typeof(object) &&
            ps[4].HasDefaultValue && ps[4].DefaultValue == null && ps[4].RawDefaultValue == null &&
            ps[4].MetadataToken == gp[4].MetadataToken)
            f |= 8;
        return f ^ x;
    }

    public static int CrossImage(int x)
    {
        var sig = new[] { typeof(int), typeof(int), typeof(string), typeof(bool), typeof(object) };
        var pe = typeof(EastCat).GetProperty("Item", sig)!;
        var pw = typeof(WestCat).GetProperty("Item", sig)!;
        var ea = pe.GetIndexParameters();
        var wa = pw.GetIndexParameters();
        var eg = pe.GetGetMethod(true)!.GetParameters();
        var wg = pw.GetGetMethod(true)!.GetParameters();
        int f = ea.Length == 5 && wa.Length == 5 &&
                !ReferenceEquals(ea[0], wa[0]) &&
                ea[0].MetadataToken == eg[0].MetadataToken && wa[0].MetadataToken == wg[0].MetadataToken &&
                ea[1].MetadataToken == wa[1].MetadataToken ? 1 : 0;
        if ((int)ea[1].DefaultValue! == -41 && (int)ea[1].RawDefaultValue! == -41 &&
            (int)wa[1].DefaultValue! == 173 && (int)wa[1].RawDefaultValue! == 173)
            f |= 2;
        if ((string)ea[2].DefaultValue! == "\u00E9\u4E1C" && (string)wa[2].RawDefaultValue! == "\u00E9\u897F" &&
            (bool)ea[3].DefaultValue! && !(bool)wa[3].DefaultValue!)
            f |= 4;
        if (ea[4].HasDefaultValue && ea[4].DefaultValue == null && wa[4].HasDefaultValue && wa[4].RawDefaultValue == null &&
            ea[0].Name == "index" && wa[2].Name == "label" && ea[3].Position == 3 && wa[4].Position == 4)
            f |= 8;
        return f ^ x;
    }

    public static int CacheAndCopy(int x)
    {
        var p = typeof(LocalCatalog).GetProperty("Item", new[] { typeof(string) })!;
        var a = p.GetIndexParameters();
        var b = p.GetIndexParameters();
        var g = p.GetGetMethod(true)!.GetParameters();
        int f = !ReferenceEquals(a, b) && ReferenceEquals(a[0], b[0]) ? 1 : 0;
        a[0] = null!;
        var c = p.GetIndexParameters();
        if (c.Length == 1 && ReferenceEquals(c[0], b[0]) && c[0].Name == "key")
            f |= 2;
        if (!ReferenceEquals(c[0], g[0]) && c[0].MetadataToken == g[0].MetadataToken)
            f |= 4;
        var sl = typeof(LocalCatalog).GetProperty("Scalar")!;
        var se = typeof(EastCat).GetProperty("Scalar")!;
        var zl1 = sl.GetIndexParameters();
        var zl2 = sl.GetIndexParameters();
        var ze = se.GetIndexParameters();
        if (zl1.Length == 0 && ReferenceEquals(zl1, zl2) && ReferenceEquals(zl1, ze))
            f |= 8;
        return f ^ x;
    }

    public static int WriteOnly(int x)
    {
        var pl = typeof(LocalCatalog).GetProperty("Item", new[] { typeof(long), typeof(long) })!;
        var al = pl.GetIndexParameters();
        var sl = pl.GetSetMethod(true)!.GetParameters();
        int f = pl.GetGetMethod(true) == null && sl.Length == 3 && al.Length == 2 &&
                al[0].Name == "wide" && al[0].Position == 0 && al[0].ParameterType == typeof(long) &&
                al[1].Name == "bias" && al[1].Position == 1 && (long)al[1].DefaultValue! == 99L &&
                al[0].MetadataToken == sl[0].MetadataToken && al[1].MetadataToken == sl[1].MetadataToken ? 1 : 0;
        var pe = typeof(EastCat).GetProperty("Item", new[] { typeof(long), typeof(int) })!;
        var ae = pe.GetIndexParameters();
        var se = pe.GetSetMethod(true)!.GetParameters();
        if (pe.GetGetMethod(true) == null && se.Length == 3 && ae.Length == 2 &&
            ae[0].Name == "wide" && ae[0].ParameterType == typeof(long) &&
            ae[1].Name == "bias" && ae[1].ParameterType == typeof(int) && (int)ae[1].DefaultValue! == -41 &&
            ae[1].MetadataToken == se[1].MetadataToken)
            f |= 2;
        var pw = typeof(WestCat).GetProperty("Item", new[] { typeof(long), typeof(int) })!;
        var aw = pw.GetIndexParameters();
        if (aw.Length == 2 && (int)aw[1].DefaultValue! == 173 && !ReferenceEquals(ae[0], aw[0]))
            f |= 4;
        var ae2 = pe.GetIndexParameters();
        if (!ReferenceEquals(ae, ae2) && ReferenceEquals(ae[0], ae2[0]) && ReferenceEquals(ae[1], ae2[1]))
            f |= 8;
        return f ^ x;
    }

    public static int InheritedFallback(int x)
    {
        var sig = new[] { typeof(short), typeof(int) };
        var plb = typeof(LocalBase).GetProperty("Item", sig)!;
        var pld = typeof(LocalCatalog).GetProperty("Item", sig)!;
        var alb = plb.GetIndexParameters();
        var ald = pld.GetIndexParameters();
        var lbg = plb.GetGetMethod(true)!.GetParameters();
        var lbs = plb.GetSetMethod(true)!.GetParameters();
        int f = alb.Length == 2 && ald.Length == 2 &&
                alb[0].MetadataToken == lbg[0].MetadataToken &&
                ald[0].MetadataToken == lbs[0].MetadataToken &&
                alb[0].MetadataToken != ald[0].MetadataToken &&
                !ReferenceEquals(alb[0], ald[0]) &&
                (int)alb[1].DefaultValue! == 13 && (int)ald[1].DefaultValue! == 13 ? 1 : 0;

        var peb = typeof(EastBase).GetProperty("Item", sig)!;
        var ped = typeof(EastCat).GetProperty("Item", sig)!;
        var aeb = peb.GetIndexParameters();
        var aed = ped.GetIndexParameters();
        var ebg = peb.GetGetMethod(true)!.GetParameters();
        var ebs = peb.GetSetMethod(true)!.GetParameters();
        if (aeb.Length == 2 && aed.Length == 2 &&
            aeb[0].MetadataToken == ebg[0].MetadataToken &&
            aed[0].MetadataToken == ebs[0].MetadataToken &&
            aeb[0].MetadataToken != aed[0].MetadataToken &&
            (int)aeb[1].DefaultValue! == 11 && (int)aed[1].DefaultValue! == 11)
            f |= 2;

        var pde = typeof(LocalDerivedFromEast).GetProperty("Item", sig)!;
        var ade = pde.GetIndexParameters();
        if (ade.Length == 2 && ade[0].MetadataToken == ebs[0].MetadataToken &&
            ade[0].MetadataToken != aeb[0].MetadataToken && (int)ade[1].DefaultValue! == 11)
            f |= 4;

        var vo = typeof(LocalDerivedFromEast).GetProperty("Item", new[] { typeof(int), typeof(string) })!;
        var avo = vo.GetIndexParameters();
        var vb = typeof(EastBase).GetProperty("Item", new[] { typeof(int), typeof(string) })!;
        var avb = vb.GetIndexParameters();
        if (avo.Length == 2 && (string)avo[1].DefaultValue! == "lfrome" &&
            avb.Length == 2 && (string)avb[1].DefaultValue! == "ebase")
            f |= 8;
        return f ^ x;
    }

    public static int AttrDefaults(int x)
    {
        var sig = new[] { typeof(int), typeof(DateTime), typeof(decimal) };
        var pl = typeof(LocalExtras).GetProperty("Item", sig)!;
        var pe = typeof(EastExt).GetProperty("Item", sig)!;
        var pw = typeof(WestExt).GetProperty("Item", sig)!;
        var al = pl.GetIndexParameters();
        var ae = pe.GetIndexParameters();
        var aw = pw.GetIndexParameters();
        int f = al.Length == 3 && al[1].ParameterType == typeof(DateTime) && al[2].ParameterType == typeof(decimal) &&
                al[1].HasDefaultValue && ((DateTime)al[1].DefaultValue!).Ticks == 638800112233445566L &&
                al[2].HasDefaultValue && (decimal)al[2].DefaultValue! == 12.5m ? 1 : 0;
        if (ae.Length == 3 && ae[1].HasDefaultValue &&
            ((DateTime)ae[1].DefaultValue!).Ticks == 638999812345678901L &&
            ((DateTime)ae[1].RawDefaultValue!).Ticks == 638999812345678901L)
            f |= 2;
        if (ae[2].HasDefaultValue && (decimal)ae[2].DefaultValue! == -19.25m && (decimal)ae[2].RawDefaultValue! == -19.25m)
            f |= 4;
        if (aw.Length == 3 && ((DateTime)aw[1].DefaultValue!).Ticks == 639111223344556677L &&
            (decimal)aw[2].DefaultValue! == 84.75m)
            f |= 8;
        return f ^ x;
    }

    public static int MissingAndNegCache(int x)
    {
        var sig = new[] { typeof(int), typeof(int), typeof(object) };
        var pe = typeof(EastExt).GetProperty("Item", sig)!;
        var pw = typeof(WestExt).GetProperty("Item", sig)!;
        var ae = pe.GetIndexParameters();
        var aw = pw.GetIndexParameters();
        int f = ae.Length == 3 &&
                !ae[0].HasDefaultValue && ae[0].DefaultValue == DBNull.Value && ae[0].RawDefaultValue == DBNull.Value ? 1 : 0;
        if (ae[1].IsOptional && !ae[1].HasDefaultValue &&
            ae[1].DefaultValue == Type.Missing && ae[1].RawDefaultValue == Type.Missing)
            f |= 2;
        if (ae[2].ParameterType == typeof(object) && ae[2].HasDefaultValue && (int)ae[2].DefaultValue! == -41 &&
            aw[2].HasDefaultValue && (int)aw[2].RawDefaultValue! == 173)
            f |= 4;
        // Repeated reads hit RuntimeParameterInfo negative default cache (m_noDefaultValue).
        if (!ae[0].HasDefaultValue && ae[0].DefaultValue == DBNull.Value &&
            !ae[1].HasDefaultValue && ae[1].RawDefaultValue == Type.Missing)
            f |= 8;
        return f ^ x;
    }

    public static int NamedAndArrays(int x)
    {
        var pl = typeof(LocalExtras).GetProperty("Item", new[] { typeof(LocalKey), typeof(int[]), typeof(string[]) })!;
        var al = pl.GetIndexParameters();
        int f = al.Length == 3 && al[0].ParameterType == typeof(LocalKey) && al[0].Name == "key" &&
                al[1].ParameterType == typeof(int[]) && al[1].HasDefaultValue && al[1].DefaultValue == null &&
                al[2].ParameterType == typeof(string[]) && al[2].HasDefaultValue && al[2].RawDefaultValue == null ? 1 : 0;

        var pe = typeof(EastExt).GetProperty("Item", new[] { typeof(EastKey), typeof(int[]), typeof(string[]) })!;
        var miss = typeof(EastExt).GetProperty("Item", new[] { typeof(WestKey), typeof(int[]), typeof(string[]) });
        var ae = pe.GetIndexParameters();
        if (miss == null && ae.Length == 3 && ae[0].ParameterType == typeof(EastKey) &&
            ae[1].ParameterType == typeof(int[]) && ae[1].DefaultValue == null &&
            ae[2].ParameterType == typeof(string[]) && ae[2].DefaultValue == null)
            f |= 2;

        var pc = typeof(EastExt).GetProperty("Item", new[] { typeof(byte), typeof(EastKey) })!;
        var ac = pc.GetIndexParameters();
        if (ac.Length == 2 && ac[0].ParameterType == typeof(byte) &&
            ac[1].ParameterType == typeof(EastKey) && ac[1].Name == "fallback" &&
            ac[1].HasDefaultValue && ac[1].DefaultValue == null && ac[1].RawDefaultValue == null)
            f |= 4;

        var prl = typeof(LocalExtras).GetProperty("Item", typeof(LocalVal), new[] { typeof(ushort), typeof(short) })!;
        var pre = typeof(EastExt).GetProperty("Item", typeof(EastVal), new[] { typeof(ushort), typeof(short) })!;
        var arl = prl.GetIndexParameters();
        var are = pre.GetIndexParameters();
        if (arl.Length == 2 && arl[0].ParameterType == typeof(ushort) && (short)arl[1].DefaultValue! == -23 &&
            are.Length == 2 && are[0].ParameterType == typeof(ushort) && (short)are[1].DefaultValue! == -17)
            f |= 8;
        return f ^ x;
    }

    public static int GenericClosed(int x)
    {
        var pli = typeof(LocalBox<int>).GetProperty("Item")!;
        var pls = typeof(LocalBox<string>).GetProperty("Item")!;
        var ali = pli.GetIndexParameters();
        var als = pls.GetIndexParameters();
        int f = ali.Length == 2 && ali[0].ParameterType == typeof(int) && ali[0].Name == "key" &&
                (int)ali[1].DefaultValue! == 9 &&
                als.Length == 2 && als[0].ParameterType == typeof(string) && (int)als[1].DefaultValue! == 9 ? 1 : 0;

        var pei = typeof(EastBoxInt).GetProperty("Item")!;
        var pes = typeof(EastBoxStr).GetProperty("Item")!;
        var aei = pei.GetIndexParameters();
        var aes = pes.GetIndexParameters();
        if (aei.Length == 2 && aei[0].ParameterType == typeof(int) && (int)aei[1].DefaultValue! == 5 &&
            aes.Length == 2 && aes[0].ParameterType == typeof(string) && (int)aes[1].DefaultValue! == 5)
            f |= 2;

        var pwi = typeof(WestBoxInt).GetProperty("Item")!;
        var awi = pwi.GetIndexParameters();
        if (awi.Length == 2 && awi[0].ParameterType == typeof(int) && (int)awi[1].DefaultValue! == 11 &&
            !ReferenceEquals(aei[0], awi[0]))
            f |= 4;

        var pp1 = typeof(LocalBox<int>).GetProperty("Plain")!;
        var pp2 = typeof(EastBoxInt).GetProperty("Plain")!;
        var zp1 = pp1.GetIndexParameters();
        var zp2 = pp2.GetIndexParameters();
        if (zp1.Length == 0 && ReferenceEquals(zp1, zp2))
            f |= 8;
        return f ^ x;
    }

    public static int LocalEnumAndRef(int x)
    {
        var pe = typeof(LocalExtras).GetProperty("Item", new[] { typeof(int), typeof(LocalMode) })!;
        var ae = pe.GetIndexParameters();
        int f = ae.Length == 2 && ae[0].ParameterType == typeof(int) && ae[1].ParameterType == typeof(LocalMode) &&
                ae[1].HasDefaultValue && ae[1].DefaultValue!.GetType() == typeof(LocalMode) &&
                (LocalMode)ae[1].DefaultValue! == LocalMode.Beta ? 1 : 0;
        if (ae[1].RawDefaultValue!.GetType() == typeof(int) && (int)ae[1].RawDefaultValue! == 44)
            f |= 2;

        var prl = typeof(LocalRefBox).GetProperty("Item")!;
        var arl = prl.GetIndexParameters();
        if (arl.Length == 2 && arl[0].Name == "slot" && arl[0].Position == 0 &&
            arl[0].ParameterType.IsByRef && arl[0].ParameterType.GetElementType() == typeof(int) &&
            arl[0].IsIn && !arl[0].IsOut && (string)arl[1].DefaultValue! == "lref")
            f |= 4;

        var pre = typeof(EastRefBox).GetProperty("Item")!;
        var are = pre.GetIndexParameters();
        if (are.Length == 2 && are[0].Name == "slot" &&
            are[0].ParameterType.IsByRef && are[0].ParameterType.GetElementType() == typeof(int) &&
            are[0].IsIn && !are[0].IsOut && (string)are[1].DefaultValue! == "\u00E9\u4E1C")
            f |= 8;
        return f ^ x;
    }

    public static int NonPublicAndOverloads(int x)
    {
        const BindingFlags np = BindingFlags.NonPublic | BindingFlags.Instance;
        var pl = typeof(LocalCatalog).GetProperty("Item", np)!;
        var al = pl.GetIndexParameters();
        int f = al.Length == 2 && al[0].Name == "priv" && al[0].ParameterType == typeof(sbyte) &&
                al[1].Name == "mask" && al[1].ParameterType == typeof(byte) && (byte)al[1].DefaultValue! == 0x33 ? 1 : 0;

        var pe = typeof(EastCat).GetProperty("Item", np)!;
        var pw = typeof(WestCat).GetProperty("Item", np)!;
        var ae = pe.GetIndexParameters();
        var aw = pw.GetIndexParameters();
        if (ae.Length == 2 && (byte)ae[1].DefaultValue! == 0x2A && aw.Length == 2 && (byte)aw[1].DefaultValue! == 0x55)
            f |= 2;

        // Enumerate properties via GetProperties and locate narrow-enum overload without typeof(NarrowMode).
        var all = typeof(LocalExtras).GetProperties(BindingFlags.Public | BindingFlags.Instance);
        int foundNarrow = 0;
        int indexerCount = 0;
        foreach (var prop in all)
        {
            var idx = prop.GetIndexParameters();
            if (idx.Length > 0) indexerCount++;
            if (idx.Length == 2 && idx[0].ParameterType == typeof(uint) && idx[1].Name == "mode")
            {
                if ((byte)idx[1].RawDefaultValue! == 7) foundNarrow++;
            }
        }
        if (foundNarrow == 1) f |= 4;
        if (indexerCount == 6) f |= 8;
        return f ^ x;
    }

    public static int NullReceiver(int x)
    {
        PropertyInfo? missing = null;
        int f = 0;
        try
        {
            _ = missing!.GetIndexParameters();
            return -1;
        }
        catch (NullReferenceException)
        {
            f |= 1;
        }
        // Recovery: valid call immediately after catching NullReferenceException.
        var p = typeof(EastCat).GetProperty("Item", new[] { typeof(long), typeof(int) })!;
        var a = p.GetIndexParameters();
        if (a.Length == 2 && a[0].Name == "wide" && (int)a[1].DefaultValue! == -41)
            f |= 14;
        return f ^ x;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> fn in new Func<int, int>[] {
            LocalMulti, CrossImage, CacheAndCopy, WriteOnly,
            InheritedFallback, AttrDefaults, MissingAndNegCache, NamedAndArrays,
            GenericClosed, LocalEnumAndRef, NonPublicAndOverloads, NullReceiver
        })
        {
            Console.Write("IndexParameters\t" + fn.Method.Name);
            foreach (int i in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + fn(i));
            Console.WriteLine();
        }
    }
}
