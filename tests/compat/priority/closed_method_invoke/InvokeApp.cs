extern alias East;
extern alias West;
using System;
using System.Reflection;
using A = East::Invoked.Cell<int>;
using B = West::Invoked.Cell<int>;
using S = East::Invoked.Cell<string>;
using Base = East::Invoked.Parent<int>;
using Arithmetic = East::Invoked.Arithmetic;

public sealed class Child : Base {}

public static class InvokeApp
{
    public static int Read(int x)
    {
        var target = new A(x ^ 5);
        var method = typeof(A).GetMethod(nameof(A.Read))!;
        object[] args = { x };
        var result = (int)method.Invoke(target, args)!;
        return (int)args[0] == x ? result : -1;
    }

    public static int Direct(int x) => new A(x ^ 5).Read(x);

    public static int Echo(int x) =>
        (int)typeof(A).GetMethod(nameof(A.Echo))!.Invoke(new A(3), new object[] { x })!;

    public static int Peek(int x) =>
        (int)typeof(A).GetMethod(nameof(A.Peek))!.Invoke(new A(x ^ 7), null)!;

    public static int Mutate(int x)
    {
        var cell = new A(0);
        var method = typeof(A).GetMethod(nameof(A.Set))!;
        var result = method.Invoke(cell, new object[] { x });
        GC.Collect();
        return result == null ? cell.Peek() : -1;
    }

    public static int Distinct(int x)
    {
        var first = typeof(A).GetMethod(nameof(A.Read))!;
        var other = typeof(S).GetMethod(nameof(S.Read))!;
        var a = (int)first.Invoke(new A(x ^ 83), new object[] { x })!;
        var b = (string)other.Invoke(new S("stored"), new object[] { "ignored" })!;
        return first != other && first.MetadataToken == other.MetadataToken && b.Length == 6 ? a : -1;
    }

    public static int Images(int x)
    {
        var first = typeof(A).GetMethod(nameof(A.Read))!;
        var other = typeof(B).GetMethod(nameof(B.Read))!;
        var west = new B(x ^ 29);
        try { first.Invoke(west, new object[] { x }); }
        catch (TargetException)
        {
            var a = (int)first.Invoke(new A(x ^ 47), new object[] { x })!;
            var b = (int)other.Invoke(west, new object[] { x })!;
            var tag = (int)typeof(B).GetMethod(nameof(B.Stamp))!.Invoke(west, new object[] { x })!;
            return first != other && first.MetadataToken == other.MetadataToken ? unchecked(a * 31 + b + tag) : -1;
        }
        return -1;
    }

    public static int WrongTarget(int x)
    {
        var method = typeof(A).GetMethod(nameof(A.Read))!;
        int flags = 0;
        try { method.Invoke(new S("other"), null); }
        catch (TargetException) { flags |= 1; }
        try { method.Invoke(null, new object[] { x }); }
        catch (TargetException) { flags |= 2; }
        return (int)method.Invoke(new A(x), new object[] { x })! ^ flags;
    }

    public static int Arguments(int x)
    {
        var method = typeof(A).GetMethod(nameof(A.Echo))!;
        var cell = new A(4);
        int flags = 0;
        try { method.Invoke(cell, null); }
        catch (TargetParameterCountException) { flags |= 1; }
        try { method.Invoke(cell, new object[] { "bad" }); }
        catch (ArgumentException) { flags |= 2; }
        if ((int)method.Invoke(cell, new object[] { null! })! == 0) flags |= 4;
        if ((int)method.Invoke(cell, new object[] { (short)-3 })! == -3) flags |= 8;
        return (int)method.Invoke(cell, new object[] { x })! ^ flags;
    }

    public static int Inherited(int x)
    {
        var query = typeof(Child).GetMethod(nameof(Base.Echo))!;
        var direct = typeof(Base).GetMethod(nameof(Base.Echo))!;
        var child = new Child();
        var left = (int)query.Invoke(child, new object[] { x })!;
        var right = (int)direct.Invoke(child, new object[] { x })!;
        return query != direct && query.HasSameMetadataDefinitionAs(direct) && left == right ? left : -5;
    }

    public static int Factory(int x)
    {
        var cell = new A(x ^ 59);
        var fn = typeof(A).GetMethod(nameof(A.Read))!.CreateDelegate<Func<int, int>>(cell);
        return (int)fn.Method.Invoke(new A(x ^ 27), new object[] { x })!;
    }

    public static int Wrapped(int x)
    {
        var cell = new A(23);
        var method = typeof(A).GetMethod(nameof(A.Fail))!;
        int flags = 0;
        try { method.Invoke(cell, new object[] { x }); }
        catch (TargetInvocationException fault)
        {
            if (fault.InnerException is NullReferenceException) flags |= 1;
        }
        try { method.Invoke(cell, BindingFlags.DoNotWrapExceptions, null, new object[] { x }, null); }
        catch (NullReferenceException) { flags |= 2; }
        return x ^ flags;
    }

    public static int Checked(int x)
    {
        var target = new Arithmetic();
        var method = typeof(Arithmetic).GetMethod(nameof(Arithmetic.Checked))!;
        int flags = 0;
        try { method.Invoke(target, new object[] { int.MaxValue }); }
        catch (TargetInvocationException fault)
        {
            if (fault.InnerException is OverflowException) flags |= 1;
        }
        try { method.Invoke(target, BindingFlags.DoNotWrapExceptions, null, new object[] { int.MaxValue }, null); }
        catch (OverflowException) { flags |= 2; }
        return (int)method.Invoke(target, new object[] { 6 })! ^ x ^ flags;
    }

    public static int Two(int x) =>
        (int)typeof(Arithmetic).GetMethod(nameof(Arithmetic.Add))!.Invoke(new Arithmetic(), new object[] { x, 17 })!;

    public static int Filter(int x)
    {
        var cell = new A(3);
        var method = typeof(A).GetMethod(nameof(A.FailAfter))!;
        // .NET's first interpreted reflection call can finish cleanup
        // before the caller's filter. Verify cleanup on that call, then
        // inspect first-pass filter ordering on the subsequent invocation.
        try { method.Invoke(cell, BindingFlags.DoNotWrapExceptions, null, new object[] { 5 }, null); }
        catch (NullReferenceException) { if (cell.Peek() != 5) return -1; }
        try { method.Invoke(cell, BindingFlags.DoNotWrapExceptions, null, new object[] { 7 }, null); }
        catch (NullReferenceException) when (cell.Peek() == 5) { return x ^ cell.Peek(); }
        return -1;
    }

    public static int Mixed(int x)
    {
        var method = typeof(S).GetMethod(nameof(S.Offset))!;
        var target = new S("hello");
        try { method.Invoke(target, new object[] { x, 9 }); }
        catch (ArgumentException)
        {
            return (int)method.Invoke(target, new object[] { "item", x })!;
        }
        return -1;
    }

    public static int Select(int x)
    {
        var select = typeof(A).GetMethod(nameof(A.Select))!;
        return (int)select.Invoke(new A(1), new object[] { "item", x })!;
    }

    public static int Mark(int x)
    {
        var mark = typeof(A).GetMethod(nameof(A.Mark))!;
        object boxed = x;
        var result = mark.Invoke(new A(0), new object[] { 0, boxed });
        return boxed == result ? (int)result! : -1;
    }

    public static void Main()
    {
        foreach (var method in typeof(InvokeApp).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var fn = method.CreateDelegate<Func<int, int>>();
            Console.Write("InvokeApp\t" + method.Name);
            foreach (var x in new[] {0, 1, -1, int.MinValue, int.MaxValue})
                Console.Write("\t" + fn(x));
            Console.WriteLine();
        }
    }
}
