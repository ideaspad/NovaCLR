using System;
using System.Reflection;
using CtorDep;

public struct LocalPair
{
    public int X;
    public int Y;

    public LocalPair(int x, int y)
    {
        X = x;
        Y = y;
    }

    private LocalPair(int x)
    {
        X = x;
        Y = -x;
    }
}

public struct LocalDefaultStruct
{
    public int Code;
    public string Tag;

    public LocalDefaultStruct()
    {
        Code = 42;
        Tag = "def";
    }

    public LocalDefaultStruct(int code, string tag)
    {
        Code = code;
        Tag = tag;
    }

    public LocalDefaultStruct(bool boom)
    {
        if (boom)
            throw new InvalidOperationException("struct-arg-boom");
        Code = 9;
        Tag = "ok";
    }
}

public struct LocalThrowingDefStruct
{
    public int Z;
    public LocalThrowingDefStruct()
    {
        throw new InvalidOperationException("struct-def-boom");
    }
}

public class LocalBox
{
    public static int CctorMark;
    static LocalBox() { CctorMark = 31; }

    public int A;
    public int B;
    public string S;
    public double D;
    public int Kind;

    public LocalBox()
    {
        A = 1;
        B = 2;
        S = "def";
        Kind = 1;
    }

    public LocalBox(int a)
    {
        A = a;
        B = 0;
        S = "i";
        Kind = 2;
    }

    public LocalBox(int a, string s)
    {
        A = a;
        B = s == null ? -1 : s.Length;
        S = s ?? "null";
        Kind = 3;
    }

    public LocalBox(double d, bool b)
    {
        A = (int)d;
        B = b ? 1 : 0;
        D = d;
        S = "db";
        Kind = 4;
    }

    public LocalBox(LocalBox other)
    {
        A = other == null ? -5 : other.A + 10;
        B = other == null ? 0 : other.B;
        S = other == null ? "none" : other.S;
        Kind = 5;
    }

    public LocalBox(LocalPair p)
    {
        A = p.X;
        B = p.Y;
        S = "pair";
        Kind = 6;
    }

    public LocalBox(int a, int b, int c, int d, int e)
    {
        A = a + b + c;
        B = d + e;
        S = "many";
        Kind = 7;
    }

    public LocalBox(bool boom, string msg)
    {
        if (boom)
            throw new InvalidOperationException(msg);
        A = msg.Length;
        B = 1;
        S = msg;
        Kind = 8;
    }

    internal LocalBox(int a, int b)
    {
        A = a;
        B = b;
        S = "int";
        Kind = 9;
    }

    private LocalBox(string s, bool b)
    {
        A = s == null ? -3 : s.Length;
        B = b ? 7 : 8;
        S = s ?? "pnull";
        Kind = 10;
    }
}

public class LocalDerived : LocalBox
{
    public int DerivedVal;
    public LocalDerived() : base(10) { DerivedVal = 20; }
    public LocalDerived(int v) : base(v) { DerivedVal = v * 3; }
}

public class LocalNoDefault
{
    public int V;
    public LocalNoDefault(int v) { V = v; }
}

public class LocalPrivateDefault
{
    public int V;
    private LocalPrivateDefault() { V = 77; }
}

public class LocalThrowingDefault
{
    public int X;
    public LocalThrowingDefault()
    {
        throw new InvalidOperationException("def-boom");
    }
}

public abstract class LocalAbstract
{
    public int A;
    protected LocalAbstract() { A = 3; }
}

public static class LocalStatic
{
    public static int S = 5;
}

public interface ILocalFace
{
    int Ping();
}

public class LocalOpen<T>
{
    public LocalOpen() { }
}

public class LocalOverloads
{
    public int Chosen;
    public int Val;

    public LocalOverloads(object o) { Chosen = 1; Val = o == null ? -1 : 1; }
    public LocalOverloads(string s) { Chosen = 2; Val = s == null ? -2 : s.Length; }
    public LocalOverloads(LocalBox b) { Chosen = 3; Val = b == null ? -3 : b.A; }
    public LocalOverloads(LocalDerived d) { Chosen = 4; Val = d == null ? -4 : d.DerivedVal; }
    public LocalOverloads(int n) { Chosen = 5; Val = n; }
}

public class LocalGcAnchor
{
    public string Label;
    public LocalBox Held;
    public int Sum;

    public LocalGcAnchor(string label, LocalBox held, int n)
    {
        for (int i = 0; i < 64; ++i)
        {
            _ = new LocalBox(i);
        }
        GC.Collect();
        Label = label;
        Held = held;
        Sum = n + (label?.Length ?? 0) + (held?.A ?? 0);
    }
}

public static class CtorInvokeCases
{
    private const BindingFlags PubInst = BindingFlags.Public | BindingFlags.Instance;
    private const BindingFlags NonPubInst = BindingFlags.NonPublic | BindingFlags.Instance;
    private const BindingFlags AllInst = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;
    private const BindingFlags DoNotWrap = BindingFlags.DoNotWrapExceptions;

    private static int Mix(int h, int v) => unchecked(h * 16777619 ^ v);

    public static int GetConstructorLocalOverloads(int x)
    {
        int h = x;
        Type t = typeof(LocalBox);
        h = Mix(h, t.GetConstructor(Type.EmptyTypes) != null ? 1 : 0);
        h = Mix(h, t.GetConstructor(new[] { typeof(int) }) != null ? 2 : 0);
        h = Mix(h, t.GetConstructor(new[] { typeof(int), typeof(string) }) != null ? 3 : 0);
        h = Mix(h, t.GetConstructor(new[] { typeof(int), typeof(int) }) == null ? 4 : 0);
        h = Mix(h, t.GetConstructor(NonPubInst, new[] { typeof(int), typeof(int) }) != null ? 5 : 0);
        h = Mix(h, t.GetConstructor(NonPubInst, null, new[] { typeof(string), typeof(bool) }, null) != null ? 6 : 0);
        h = Mix(h, t.GetConstructor(AllInst, null, CallingConventions.Any, new[] { typeof(LocalPair) }, null) != null ? 7 : 0);
        h = Mix(h, t.GetConstructor(PubInst, null, CallingConventions.Standard, new[] { typeof(double), typeof(bool) }, null) != null ? 8 : 0);
        h = Mix(h, t.GetConstructor(new[] { typeof(long), typeof(long) }) == null ? 9 : 0);
        try { _ = t.GetConstructor((Type[])null!); h = Mix(h, -1); }
        catch (ArgumentNullException) { h = Mix(h, 11); }
        try { _ = t.GetConstructor(new Type[] { typeof(int), null! }); h = Mix(h, -2); }
        catch (ArgumentNullException) { h = Mix(h, 12); }
        return h;
    }

    public static int GetConstructorsLocalFlags(int x)
    {
        int h = x;
        Type t = typeof(LocalBox);
        h = Mix(h, t.GetConstructors().Length);
        h = Mix(h, t.GetConstructors(PubInst).Length);
        h = Mix(h, t.GetConstructors(NonPubInst).Length);
        h = Mix(h, t.GetConstructors(AllInst).Length);
        h = Mix(h, t.GetConstructors(BindingFlags.Static | BindingFlags.NonPublic).Length);
        h = Mix(h, typeof(LocalAbstract).GetConstructors().Length);
        h = Mix(h, typeof(LocalAbstract).GetConstructors(NonPubInst).Length);
        h = Mix(h, typeof(LocalStatic).GetConstructors(AllInst).Length);
        h = Mix(h, typeof(ILocalFace).GetConstructors(AllInst).Length);
        h = Mix(h, typeof(LocalPair).GetConstructors().Length);
        h = Mix(h, typeof(LocalPair).GetConstructors(AllInst).Length);
        h = Mix(h, typeof(LocalDefaultStruct).GetConstructors().Length);
        return h;
    }

    public static int GetConstructorRemote(int x)
    {
        int h = x;
        Type rp = typeof(RemotePoint);
        h = Mix(h, rp.GetConstructors().Length);
        h = Mix(h, rp.GetConstructors(NonPubInst).Length);
        h = Mix(h, rp.GetConstructors(AllInst).Length);
        h = Mix(h, rp.GetConstructor(Type.EmptyTypes) != null ? 1 : 0);
        h = Mix(h, rp.GetConstructor(new[] { typeof(int), typeof(int) }) != null ? 2 : 0);
        h = Mix(h, rp.GetConstructor(NonPubInst, new[] { typeof(int) }) != null ? 3 : 0);
        h = Mix(h, rp.GetConstructor(NonPubInst, null, new[] { typeof(string), typeof(int), typeof(bool) }, null) != null ? 4 : 0);
        h = Mix(h, rp.GetConstructor(AllInst, null, CallingConventions.Any, new[] { typeof(RemoteTag) }, null) != null ? 5 : 0);
        h = Mix(h, typeof(RemoteSub).GetConstructors().Length);
        h = Mix(h, typeof(RemoteSub).GetConstructors(AllInst).Length);
        h = Mix(h, typeof(RemoteAbstract).GetConstructors(NonPubInst).Length);
        h = Mix(h, typeof(RemoteStatic).GetConstructors(AllInst).Length);
        h = Mix(h, typeof(IRemoteContract).GetConstructors(AllInst).Length);
        h = Mix(h, typeof(RemoteVal).GetConstructors().Length);
        h = Mix(h, typeof(RemoteDefVal).GetConstructors().Length);
        return h;
    }

    public static int CtorInvokeLocalBasic(int x)
    {
        int h = x;
        Type t = typeof(LocalBox);
        var b0 = (LocalBox)t.GetConstructor(Type.EmptyTypes)!.Invoke(null);
        h = Mix(h, b0.A * 10 + b0.B + b0.Kind);
        var b0e = (LocalBox)t.GetConstructor(Type.EmptyTypes)!.Invoke(Array.Empty<object>());
        h = Mix(h, b0e.S.Length + b0e.Kind);
        int a = (x & 31) + 3;
        var b1 = (LocalBox)t.GetConstructor(new[] { typeof(int) })!.Invoke(new object[] { a });
        h = Mix(h, b1.A * 17 + b1.Kind);
        var b1n = (LocalBox)t.GetConstructor(new[] { typeof(int) })!.Invoke(new object?[] { null });
        h = Mix(h, b1n.A * 19 + b1n.Kind);
        var b2 = (LocalBox)t.GetConstructor(new[] { typeof(int), typeof(string) })!.Invoke(new object[] { a, "hello" });
        h = Mix(h, b2.A + b2.B * 3 + b2.Kind);
        var b2n = (LocalBox)t.GetConstructor(new[] { typeof(int), typeof(string) })!.Invoke(new object?[] { a, null });
        h = Mix(h, b2n.A + b2n.B * 5 + b2n.S.Length);
        var bdb = (LocalBox)t.GetConstructor(new[] { typeof(double), typeof(bool) })!.Invoke(new object[] { 12.5, true });
        h = Mix(h, bdb.A * 7 + bdb.B + (int)(bdb.D * 2.0));
        var bref = (LocalBox)t.GetConstructor(new[] { typeof(LocalBox) })!.Invoke(new object[] { b1 });
        h = Mix(h, bref.A * 11 + bref.Kind);
        var bpair = (LocalBox)t.GetConstructor(new[] { typeof(LocalPair) })!.Invoke(new object[] { new LocalPair(a, a + 4) });
        h = Mix(h, bpair.A * 13 + bpair.B + bpair.Kind);
        var bmany = (LocalBox)t.GetConstructor(new[] { typeof(int), typeof(int), typeof(int), typeof(int), typeof(int) })!
            .Invoke(new object[] { 1, 2, 3, 4, a });
        h = Mix(h, bmany.A * 23 + bmany.B + bmany.Kind);
        return h;
    }

    public static int CtorInvokeLocalNonPublicAndWidening(int x)
    {
        int h = x;
        Type t = typeof(LocalBox);
        int a = (x & 15) + 2;
        var bi = (LocalBox)t.GetConstructor(NonPubInst, new[] { typeof(int), typeof(int) })!
            .Invoke(BindingFlags.Default, null, new object[] { a, a + 5 }, null);
        h = Mix(h, bi.A * 7 + bi.B + bi.Kind);
        var bp = (LocalBox)t.GetConstructor(NonPubInst, new[] { typeof(string), typeof(bool) })!
            .Invoke(BindingFlags.Default, null, new object[] { "priv", true }, null);
        h = Mix(h, bp.A * 11 + bp.B + bp.Kind);
        var lpd = (LocalPrivateDefault)typeof(LocalPrivateDefault).GetConstructor(NonPubInst, Type.EmptyTypes)!.Invoke(null);
        h = Mix(h, lpd.V);
        // Primitive widening: byte/short/char -> int
        var wb = (LocalBox)t.GetConstructor(new[] { typeof(int) })!.Invoke(new object[] { (byte)9 });
        var ws = (LocalBox)t.GetConstructor(new[] { typeof(int) })!.Invoke(new object[] { (short)14 });
        var wc = (LocalBox)t.GetConstructor(new[] { typeof(int) })!.Invoke(new object[] { 'A' });
        h = Mix(h, wb.A * 3 + ws.A * 5 + wc.A);
        return h;
    }

    public static int CtorInvokeRemoteClasses(int x)
    {
        int h = x;
        Type rp = typeof(RemotePoint);
        int a = (x & 31) + 4;
        var r0 = (RemotePoint)rp.GetConstructor(Type.EmptyTypes)!.Invoke(null);
        h = Mix(h, r0.X * 10 + r0.Y + r0.Kind);
        var r2 = (RemotePoint)rp.GetConstructor(new[] { typeof(int), typeof(int) })!.Invoke(new object[] { a, a + 3 });
        h = Mix(h, r2.X * 7 + r2.Y + r2.Kind);
        var rs = (RemotePoint)rp.GetConstructor(new[] { typeof(string), typeof(int) })!.Invoke(new object[] { "rem", a });
        h = Mix(h, rs.X + rs.Y * 5 + rs.Kind);
        var rdb = (RemotePoint)rp.GetConstructor(new[] { typeof(double), typeof(bool) })!.Invoke(new object[] { 6.0, true });
        h = Mix(h, rdb.X * 3 + rdb.Y + rdb.Kind);
        var rtag = (RemoteTag)typeof(RemoteTag).GetConstructor(new[] { typeof(string) })!.Invoke(new object[] { "taggy" });
        var rref = (RemotePoint)rp.GetConstructor(new[] { typeof(RemoteTag) })!.Invoke(new object[] { rtag });
        h = Mix(h, rref.X * 13 + rref.Y + rref.Kind);
        var rmany = (RemotePoint)rp.GetConstructor(new[] { typeof(int), typeof(int), typeof(int), typeof(int), typeof(int) })!
            .Invoke(new object[] { 2, 3, 4, 5, a });
        h = Mix(h, rmany.X * 17 + rmany.Y + rmany.Kind);
        var rint = (RemotePoint)rp.GetConstructor(NonPubInst, new[] { typeof(int) })!.Invoke(new object[] { a });
        h = Mix(h, rint.X + rint.Y + rint.Kind);
        var rpriv = (RemotePoint)rp.GetConstructor(NonPubInst, new[] { typeof(string), typeof(int), typeof(bool) })!
            .Invoke(new object[] { "sec", a, false });
        h = Mix(h, rpriv.X + rpriv.Y * 2 + rpriv.Tag.Length + rpriv.Kind);
        var subPub = (RemoteSub)typeof(RemoteSub).GetConstructor(new[] { typeof(int) })!.Invoke(new object[] { a });
        h = Mix(h, subPub.X + subPub.Y + subPub.Extra);
        var subPriv = (RemoteSub)typeof(RemoteSub).GetConstructor(NonPubInst, Type.EmptyTypes)!.Invoke(null);
        h = Mix(h, subPriv.X + subPriv.Y + subPriv.Extra);
        return h;
    }

    public static int CtorInvokeStructs(int x)
    {
        int h = x;
        int a = (x & 31) + 5;
        var p1 = (LocalPair)typeof(LocalPair).GetConstructor(new[] { typeof(int), typeof(int) })!.Invoke(new object[] { a, a + 7 });
        h = Mix(h, p1.X * 11 + p1.Y);
        var p2 = (LocalPair)typeof(LocalPair).GetConstructor(NonPubInst, new[] { typeof(int) })!.Invoke(new object[] { a });
        h = Mix(h, p2.X * 13 + p2.Y);
        var d0 = (LocalDefaultStruct)typeof(LocalDefaultStruct).GetConstructor(Type.EmptyTypes)!.Invoke(null);
        h = Mix(h, d0.Code * 3 + d0.Tag.Length);
        var d2 = (LocalDefaultStruct)typeof(LocalDefaultStruct).GetConstructor(new[] { typeof(int), typeof(string) })!
            .Invoke(new object[] { a, "st" });
        h = Mix(h, d2.Code * 5 + d2.Tag.Length);
        var rv = (RemoteVal)typeof(RemoteVal).GetConstructor(new[] { typeof(int), typeof(int) })!.Invoke(new object[] { a, a + 2 });
        h = Mix(h, rv.A * 7 + rv.B);
        var rdv0 = (RemoteDefVal)typeof(RemoteDefVal).GetConstructor(Type.EmptyTypes)!.Invoke(null);
        var rdv1 = (RemoteDefVal)typeof(RemoteDefVal).GetConstructor(new[] { typeof(int) })!.Invoke(new object[] { a + 9 });
        h = Mix(h, rdv0.K * 3 + rdv1.K);
        return h;
    }

    public static int ActivatorTypeDefault(int x)
    {
        int h = x;
        var lb = (LocalBox)Activator.CreateInstance(typeof(LocalBox))!;
        h = Mix(h, lb.A * 10 + lb.B + lb.Kind);
        var lpd = (LocalPrivateDefault)Activator.CreateInstance(typeof(LocalPrivateDefault), true)!;
        h = Mix(h, lpd.V);
        try { _ = Activator.CreateInstance(typeof(LocalPrivateDefault), false); h = Mix(h, -1); }
        catch (MissingMethodException) { h = Mix(h, 21); }
        try { _ = Activator.CreateInstance(typeof(LocalNoDefault)); h = Mix(h, -2); }
        catch (MissingMethodException) { h = Mix(h, 22); }
        var rp = (RemotePoint)Activator.CreateInstance(typeof(RemotePoint))!;
        h = Mix(h, rp.X * 10 + rp.Y + rp.Kind);
        var rpd = (RemotePrivateDefault)Activator.CreateInstance(typeof(RemotePrivateDefault), true)!;
        h = Mix(h, rpd.Val);
        try { _ = Activator.CreateInstance(typeof(RemotePrivateDefault)); h = Mix(h, -3); }
        catch (MissingMethodException) { h = Mix(h, 23); }
        try { _ = Activator.CreateInstance(typeof(RemoteNoDefault)); h = Mix(h, -4); }
        catch (MissingMethodException) { h = Mix(h, 24); }
        var rs = (RemoteSub)Activator.CreateInstance(typeof(RemoteSub), true)!;
        h = Mix(h, rs.X + rs.Y + rs.Extra);
        // Structs via Activator.CreateInstance(Type)
        var lp = (LocalPair)Activator.CreateInstance(typeof(LocalPair))!;
        h = Mix(h, lp.X * 3 + lp.Y + 100);
        var lds = (LocalDefaultStruct)Activator.CreateInstance(typeof(LocalDefaultStruct))!;
        h = Mix(h, lds.Code * 5 + lds.Tag.Length);
        var rv = (RemoteVal)Activator.CreateInstance(typeof(RemoteVal))!;
        var rdv = (RemoteDefVal)Activator.CreateInstance(typeof(RemoteDefVal))!;
        h = Mix(h, rv.A + rv.B + rdv.K);
        // Builtin types
        int zi = (int)Activator.CreateInstance(typeof(int))!;
        object zo = Activator.CreateInstance(typeof(object))!;
        h = Mix(h, zi + (zo != null ? 31 : 0));
        return h;
    }

    public static int ActivatorTypeArgs(int x)
    {
        int h = x;
        int a = (x & 31) + 6;
        var b0 = (LocalBox)Activator.CreateInstance(typeof(LocalBox), Array.Empty<object>())!;
        var b1 = (LocalBox)Activator.CreateInstance(typeof(LocalBox), new object[] { a })!;
        var b2 = (LocalBox)Activator.CreateInstance(typeof(LocalBox), new object[] { a, "abc" })!;
        var b5 = (LocalBox)Activator.CreateInstance(typeof(LocalBox), new object[] { 1, 2, 3, 4, a })!;
        h = Mix(h, b0.Kind + b1.A + b2.B + b5.A + b5.B);
        var bint = (LocalBox)Activator.CreateInstance(typeof(LocalBox), NonPubInst, null, new object[] { a, a + 1 }, null)!;
        var bpriv = (LocalBox)Activator.CreateInstance(typeof(LocalBox), NonPubInst, null, new object[] { "xyz", false }, null)!;
        h = Mix(h, bint.A + bint.B + bint.Kind + bpriv.A + bpriv.B + bpriv.Kind);
        var r2 = (RemotePoint)Activator.CreateInstance(typeof(RemotePoint), new object[] { a, a + 2 })!;
        var rint = (RemotePoint)Activator.CreateInstance(typeof(RemotePoint), NonPubInst, null, new object[] { a }, null)!;
        var rsub = (RemoteSub)Activator.CreateInstance(typeof(RemoteSub), new object[] { a })!;
        h = Mix(h, r2.X + r2.Y + rint.X + rint.Kind + rsub.Extra);
        var p = (LocalPair)Activator.CreateInstance(typeof(LocalPair), new object[] { a, a + 3 })!;
        var pp = (LocalPair)Activator.CreateInstance(typeof(LocalPair), NonPubInst, null, new object[] { a }, null)!;
        var ds = (LocalDefaultStruct)Activator.CreateInstance(typeof(LocalDefaultStruct), new object[] { a, "ok" })!;
        var rv = (RemoteVal)Activator.CreateInstance(typeof(RemoteVal), new object[] { a, a + 8 })!;
        var rdv = (RemoteDefVal)Activator.CreateInstance(typeof(RemoteDefVal), new object[] { a + 11 })!;
        h = Mix(h, p.X + p.Y + pp.Y + ds.Code + ds.Tag.Length + rv.A + rv.B + rdv.K);
        // 6-arg overload with null activationAttributes
        var b6 = (LocalBox)Activator.CreateInstance(typeof(LocalBox), PubInst, null, new object[] { a }, null, null)!;
        h = Mix(h, b6.A + b6.Kind);
        return h;
    }

    public static int ActivatorGenericT(int x)
    {
        int h = x;
        LocalBox lb = Activator.CreateInstance<LocalBox>();
        LocalDerived ld = Activator.CreateInstance<LocalDerived>();
        RemotePoint rp = Activator.CreateInstance<RemotePoint>();
        LocalPair lp = Activator.CreateInstance<LocalPair>();
        LocalDefaultStruct lds = Activator.CreateInstance<LocalDefaultStruct>();
        RemoteVal rv = Activator.CreateInstance<RemoteVal>();
        RemoteDefVal rdv = Activator.CreateInstance<RemoteDefVal>();
        int iv = Activator.CreateInstance<int>();
        double dv = Activator.CreateInstance<double>();
        bool bv = Activator.CreateInstance<bool>();
        object ov = Activator.CreateInstance<object>();
        h = Mix(h, lb.A + lb.B + ld.DerivedVal + rp.X + rp.Y);
        h = Mix(h, lp.X + lp.Y + lds.Code + lds.Tag.Length + rv.A + rv.B + rdv.K);
        h = Mix(h, iv + (int)dv + (bv ? 1 : 0) + (ov != null ? 7 : 0));
        try { _ = Activator.CreateInstance<LocalNoDefault>(); h = Mix(h, -1); }
        catch (MissingMethodException) { h = Mix(h, 41); }
        try { _ = Activator.CreateInstance<LocalPrivateDefault>(); h = Mix(h, -2); }
        catch (MissingMethodException) { h = Mix(h, 42); }
        try { _ = Activator.CreateInstance<RemoteNoDefault>(); h = Mix(h, -3); }
        catch (MissingMethodException) { h = Mix(h, 43); }
        try { _ = Activator.CreateInstance<string>(); h = Mix(h, -4); }
        catch (MissingMethodException) { h = Mix(h, 44); }
        return h;
    }

    public static int ExceptionWrappingAndUnwrap(int x)
    {
        int h = x;
        // 1. ConstructorInfo.Invoke wraps in TargetInvocationException
        var bc = typeof(LocalBox).GetConstructor(new[] { typeof(bool), typeof(string) })!;
        try { _ = bc.Invoke(new object[] { true, "local-err" }); h = Mix(h, -1); }
        catch (TargetInvocationException tie)
        {
            h = Mix(h, tie.InnerException is InvalidOperationException ioe && ioe.Message == "local-err" ? 101 : -101);
        }
        // 2. ConstructorInfo.Invoke with DoNotWrapExceptions propagates directly
        try { _ = bc.Invoke(DoNotWrap, null, new object[] { true, "direct-err" }, null); h = Mix(h, -2); }
        catch (InvalidOperationException ioe)
        {
            h = Mix(h, ioe.Message == "direct-err" ? 102 : -102);
        }
        // 3. Remote class throwing ctor wrapped & unwrapped
        var rc = typeof(RemotePoint).GetConstructor(new[] { typeof(bool), typeof(int) })!;
        try { _ = rc.Invoke(new object[] { true, 9 }); h = Mix(h, -3); }
        catch (TargetInvocationException tie)
        {
            h = Mix(h, tie.InnerException is InvalidOperationException ioe && ioe.Message == "remote-boom" ? 103 : -103);
        }
        try { _ = rc.Invoke(DoNotWrap, null, new object[] { true, 9 }, null); h = Mix(h, -4); }
        catch (InvalidOperationException ioe)
        {
            h = Mix(h, ioe.Message == "remote-boom" ? 104 : -104);
        }
        // 4. Struct throwing ctor wrapped & unwrapped
        var sc = typeof(LocalDefaultStruct).GetConstructor(new[] { typeof(bool) })!;
        try { _ = sc.Invoke(new object[] { true }); h = Mix(h, -5); }
        catch (TargetInvocationException tie)
        {
            h = Mix(h, tie.InnerException is InvalidOperationException ioe && ioe.Message == "struct-arg-boom" ? 105 : -105);
        }
        try { _ = sc.Invoke(DoNotWrap, null, new object[] { true }, null); h = Mix(h, -6); }
        catch (InvalidOperationException ioe)
        {
            h = Mix(h, ioe.Message == "struct-arg-boom" ? 106 : -106);
        }
        // 5. Activator.CreateInstance(Type) wrapped, 5-arg DoNotWrap unwrapped
        try { _ = Activator.CreateInstance(typeof(LocalThrowingDefault)); h = Mix(h, -7); }
        catch (TargetInvocationException tie)
        {
            h = Mix(h, tie.InnerException is InvalidOperationException ioe && ioe.Message == "def-boom" ? 107 : -107);
        }
        try { _ = Activator.CreateInstance(typeof(LocalThrowingDefault), PubInst | DoNotWrap, null, null, null); h = Mix(h, -8); }
        catch (InvalidOperationException ioe)
        {
            h = Mix(h, ioe.Message == "def-boom" ? 108 : -108);
        }
        // 6. Activator.CreateInstance<T>() class & struct wrapped
        try { _ = Activator.CreateInstance<LocalThrowingDefault>(); h = Mix(h, -9); }
        catch (TargetInvocationException tie)
        {
            h = Mix(h, tie.InnerException is InvalidOperationException ioe && ioe.Message == "def-boom" ? 109 : -109);
        }
        try { _ = Activator.CreateInstance<LocalThrowingDefStruct>(); h = Mix(h, -10); }
        catch (TargetInvocationException tie)
        {
            h = Mix(h, tie.InnerException is InvalidOperationException ioe && ioe.Message == "struct-def-boom" ? 110 : -110);
        }
        return h;
    }

    public static int ErrorNullCountAndArgument(int x)
    {
        int h = x;
        try { _ = Activator.CreateInstance((Type)null!); h = Mix(h, -1); }
        catch (ArgumentNullException) { h = Mix(h, 201); }
        try { _ = Activator.CreateInstance((Type)null!, true); h = Mix(h, -2); }
        catch (ArgumentNullException) { h = Mix(h, 202); }
        try { _ = Activator.CreateInstance((Type)null!, Array.Empty<object>()); h = Mix(h, -3); }
        catch (ArgumentNullException) { h = Mix(h, 203); }
        try { _ = Activator.CreateInstance((Type)null!, BindingFlags.Default, null, null, null); h = Mix(h, -4); }
        catch (ArgumentNullException) { h = Mix(h, 204); }

        var c1 = typeof(LocalBox).GetConstructor(new[] { typeof(int) })!;
        try { _ = c1.Invoke(Array.Empty<object>()); h = Mix(h, -5); }
        catch (TargetParameterCountException) { h = Mix(h, 205); }
        try { _ = c1.Invoke(new object[] { 1, 2 }); h = Mix(h, -6); }
        catch (TargetParameterCountException) { h = Mix(h, 206); }
        try { _ = c1.Invoke(new object[] { "not-int" }); h = Mix(h, -7); }
        catch (ArgumentException) { h = Mix(h, 207); }

        var c2 = typeof(LocalBox).GetConstructor(new[] { typeof(int), typeof(string) })!;
        try { _ = c2.Invoke(new object[] { 1, 2 }); h = Mix(h, -8); }
        catch (ArgumentException) { h = Mix(h, 208); }

        var cp = typeof(LocalBox).GetConstructor(new[] { typeof(LocalPair) })!;
        try { _ = cp.Invoke(new object[] { 42 }); h = Mix(h, -9); }
        catch (ArgumentException) { h = Mix(h, 209); }

        try { _ = Activator.CreateInstance(typeof(LocalBox), new object[] { 1, 2, 3 }); h = Mix(h, -10); }
        catch (MissingMethodException) { h = Mix(h, 210); }
        return h;
    }

    public static int ErrorAbstractStaticInterfaceOpenGeneric(int x)
    {
        int h = x;
        var laCtor = typeof(LocalAbstract).GetConstructor(NonPubInst, Type.EmptyTypes)!;
        try { _ = laCtor.Invoke(null); h = Mix(h, -1); }
        catch (MemberAccessException) { h = Mix(h, 301); }

        var raCtor = typeof(RemoteAbstract).GetConstructor(NonPubInst, Type.EmptyTypes)!;
        try { _ = raCtor.Invoke(null); h = Mix(h, -2); }
        catch (MemberAccessException) { h = Mix(h, 302); }

        var loCtor = typeof(LocalOpen<>).GetConstructor(Type.EmptyTypes)!;
        try { _ = loCtor.Invoke(null); h = Mix(h, -3); }
        catch (MemberAccessException) { h = Mix(h, 303); }

        var roCtor = typeof(RemoteGeneric<>).GetConstructor(Type.EmptyTypes)!;
        try { _ = roCtor.Invoke(null); h = Mix(h, -4); }
        catch (MemberAccessException) { h = Mix(h, 304); }

        try { _ = Activator.CreateInstance(typeof(LocalAbstract)); h = Mix(h, -5); }
        catch (MissingMethodException) { h = Mix(h, 305); }
        catch (MemberAccessException) { h = Mix(h, 355); }

        try { _ = Activator.CreateInstance(typeof(LocalAbstract), true); h = Mix(h, -6); }
        catch (MissingMethodException) { h = Mix(h, 306); }
        catch (MemberAccessException) { h = Mix(h, 356); }

        try { _ = Activator.CreateInstance(typeof(RemoteAbstract)); h = Mix(h, -7); }
        catch (MissingMethodException) { h = Mix(h, 307); }
        catch (MemberAccessException) { h = Mix(h, 357); }

        try { _ = Activator.CreateInstance(typeof(LocalStatic)); h = Mix(h, -8); }
        catch (MissingMethodException) { h = Mix(h, 308); }
        catch (MemberAccessException) { h = Mix(h, 358); }

        try { _ = Activator.CreateInstance(typeof(RemoteStatic)); h = Mix(h, -9); }
        catch (MissingMethodException) { h = Mix(h, 309); }
        catch (MemberAccessException) { h = Mix(h, 359); }

        try { _ = Activator.CreateInstance(typeof(ILocalFace)); h = Mix(h, -10); }
        catch (MissingMethodException) { h = Mix(h, 310); }
        catch (MemberAccessException) { h = Mix(h, 360); }

        try { _ = Activator.CreateInstance(typeof(IRemoteContract)); h = Mix(h, -11); }
        catch (MissingMethodException) { h = Mix(h, 311); }
        catch (MemberAccessException) { h = Mix(h, 361); }

        try { _ = Activator.CreateInstance(typeof(LocalOpen<>)); h = Mix(h, -12); }
        catch (ArgumentException) { h = Mix(h, 312); }

        try { _ = Activator.CreateInstance(typeof(RemoteGeneric<>)); h = Mix(h, -13); }
        catch (ArgumentException) { h = Mix(h, 313); }

        try { _ = Activator.CreateInstance<LocalAbstract>(); h = Mix(h, -14); }
        catch (MissingMethodException) { h = Mix(h, 314); }
        catch (MemberAccessException) { h = Mix(h, 364); }

        try { _ = Activator.CreateInstance<ILocalFace>(); h = Mix(h, -15); }
        catch (MissingMethodException) { h = Mix(h, 315); }
        catch (MemberAccessException) { h = Mix(h, 365); }

        return h;
    }

    public static int ActivatorOverloadResolution(int x)
    {
        int h = x;
        var o1 = (LocalOverloads)Activator.CreateInstance(typeof(LocalOverloads), new object[] { "hello" })!;
        var o2 = (LocalOverloads)Activator.CreateInstance(typeof(LocalOverloads), new object[] { new LocalDerived(4) })!;
        var o3 = (LocalOverloads)Activator.CreateInstance(typeof(LocalOverloads), new object[] { new LocalBox(9) })!;
        var o4 = (LocalOverloads)Activator.CreateInstance(typeof(LocalOverloads), new object[] { new object() })!;
        var o5 = (LocalOverloads)Activator.CreateInstance(typeof(LocalOverloads), new object[] { (short)12 })!;
        h = Mix(h, o1.Chosen * 10 + o1.Val);
        h = Mix(h, o2.Chosen * 10 + o2.Val);
        h = Mix(h, o3.Chosen * 10 + o3.Val);
        h = Mix(h, o4.Chosen * 10 + o4.Val);
        h = Mix(h, o5.Chosen * 10 + o5.Val);
        return h;
    }

    public static int GcRootingAcrossCollect(int x)
    {
        int h = x;
        int n = (x & 31) + 7;
        string lbl = "anchor-" + n.ToString();
        var held = new LocalBox(n);
        object[] args = new object[] { lbl, held, n };
        var ctor = typeof(LocalGcAnchor).GetConstructor(new[] { typeof(string), typeof(LocalBox), typeof(int) })!;
        var inst1 = (LocalGcAnchor)ctor.Invoke(args);
        GC.Collect();
        h = Mix(h, inst1.Sum + inst1.Label.Length + inst1.Held.A + ((string)args[0]).Length + ((LocalBox)args[1]).A);
        var inst2 = (LocalGcAnchor)Activator.CreateInstance(typeof(LocalGcAnchor), args)!;
        GC.Collect();
        h = Mix(h, inst2.Sum + inst2.Label.Length + inst2.Held.A);
        var st = (LocalDefaultStruct)Activator.CreateInstance(typeof(LocalDefaultStruct), new object[] { n, lbl })!;
        GC.Collect();
        h = Mix(h, st.Code + st.Tag.Length);
        return h;
    }

    public static void Main()
    {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        string[] names = [
            nameof(GetConstructorLocalOverloads),
            nameof(GetConstructorsLocalFlags),
            nameof(GetConstructorRemote),
            nameof(CtorInvokeLocalBasic),
            nameof(CtorInvokeLocalNonPublicAndWidening),
            nameof(CtorInvokeRemoteClasses),
            nameof(CtorInvokeStructs),
            nameof(ActivatorTypeDefault),
            nameof(ActivatorTypeArgs),
            nameof(ActivatorGenericT),
            nameof(ExceptionWrappingAndUnwrap),
            nameof(ErrorNullCountAndArgument),
            nameof(ErrorAbstractStaticInterfaceOpenGeneric),
            nameof(ActivatorOverloadResolution),
            nameof(GcRootingAcrossCollect),
        ];
        var t = typeof(CtorInvokeCases);
        foreach (string name in names)
        {
            var fn = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), t.GetMethod(name)!);
            Console.WriteLine("CtorInvokeCases\t" + name + "\t" + string.Join("\t", Array.ConvertAll(xs, fn)));
        }
    }
}
