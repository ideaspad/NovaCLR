using System;

namespace CtorDep;

public class RemoteTag
{
    public readonly string Label;
    public RemoteTag(string label)
    {
        Label = label;
    }
}

public class RemotePoint
{
    public int X;
    public int Y;
    public string Tag;
    public int Kind;

    public RemotePoint()
    {
        X = 7;
        Y = 11;
        Tag = "def";
        Kind = 1;
    }

    public RemotePoint(int x, int y)
    {
        X = x;
        Y = y;
        Tag = "xy";
        Kind = 2;
    }

    public RemotePoint(string tag, int x)
    {
        X = x;
        Y = tag == null ? -1 : tag.Length;
        Tag = tag ?? "null";
        Kind = 3;
    }

    public RemotePoint(double d, bool b)
    {
        X = (int)d;
        Y = b ? 1 : 0;
        Tag = "db";
        Kind = 4;
    }

    public RemotePoint(RemoteTag tag)
    {
        X = tag == null ? -2 : tag.Label.Length;
        Y = 10;
        Tag = tag == null ? "none" : tag.Label;
        Kind = 5;
    }

    public RemotePoint(int a, int b, int c, int d, int e)
    {
        X = a + b + c;
        Y = d + e;
        Tag = "many";
        Kind = 6;
    }

    public RemotePoint(bool explode, int code)
    {
        if (explode)
            throw new InvalidOperationException("remote-boom");
        X = code;
        Y = 0;
        Tag = "ok";
        Kind = 7;
    }

    internal RemotePoint(int onlyInternal)
    {
        X = onlyInternal;
        Y = 100;
        Tag = "int";
        Kind = 8;
    }

    private RemotePoint(string secret, int code, bool flag)
    {
        X = code;
        Y = flag ? 1 : 0;
        Tag = secret ?? "pnull";
        Kind = 9;
    }
}

public class RemoteSub : RemotePoint
{
    public int Extra;

    private RemoteSub() : base(3, 4)
    {
        Extra = 55;
    }

    public RemoteSub(int x) : base(x, x * 2)
    {
        Extra = x + 10;
    }
}

public class RemoteNoDefault
{
    public int V;
    public RemoteNoDefault(int v) { V = v; }
}

public class RemotePrivateDefault
{
    public int Val;
    private RemotePrivateDefault() { Val = 99; }
}

public abstract class RemoteAbstract
{
    public int A;
    protected RemoteAbstract() { A = 1; }
}

public static class RemoteStatic
{
    public static int Mark = 7;
}

public interface IRemoteContract
{
    int Ping();
}

public class RemoteGeneric<T>
{
    public RemoteGeneric() { }
}

public struct RemoteVal
{
    public int A;
    public int B;
    public RemoteVal(int a, int b)
    {
        A = a;
        B = b;
    }
}

public struct RemoteDefVal
{
    public int K;
    public RemoteDefVal()
    {
        K = 123;
    }
    public RemoteDefVal(int k)
    {
        K = k;
    }
}
