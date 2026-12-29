extern alias West;

using System;
using System.Diagnostics;
using System.Reflection;
using B = Shared.Parent<int>;
using S = Shared.Parent<string>;
using W = West::Shared.Parent<int>;
using D = Shared.Child;
using G = Shared.Branch<int>;

public class LocalChild : B {}
public sealed class LocalLayer : LocalChild {}

public static class Probe
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int result = 17;
        for (int i = 0; i < text.Length; ++i)
            result = unchecked(result * 31 + text[i]);
        return result;
    }

    public static int Owner(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return m.DeclaringType == typeof(B) ? x : -1;
    }

    public static int Reflected(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return m.ReflectedType == typeof(B) ? x : -1;
    }

    public static int Token(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return m.MetadataToken ^ x;
    }

    public static int TypeToken(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return m.DeclaringType.MetadataToken ^ x;
    }

    public static int FullName(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return Hash(m.DeclaringType.FullName);
    }

    public static int Module(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return Hash(m.Module.Name);
    }

    public static int Assembly(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return Hash(m.DeclaringType.Assembly.FullName);
    }

    public static int SameType(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return m.DeclaringType == m.ReflectedType ? 1 : 0;
    }

    public static int Other(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return m.HasSameMetadataDefinitionAs(typeof(S).GetMethod("Pass")) ? 1 : 0;
    }

    public static int West(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return m.HasSameMetadataDefinitionAs(typeof(W).GetMethod("Pass")) ? 1 : 0;
    }

    public static int Definition(int x)
    {
        var m = typeof(B).GetMethod("Pass");
        return m.DeclaringType.GetGenericTypeDefinition() == typeof(Shared.Parent<>) ? 1 : 0;
    }

    public static int Child(int x)
    {
        var m = typeof(D).GetMethod("Pass");
        return (m.DeclaringType == typeof(B) ? 1 : 0)
            | (m.ReflectedType == typeof(D) ? 2 : 0)
            | (m.Module == typeof(B).Module ? 4 : 0)
            | (m.MetadataToken == typeof(B).GetMethod("Pass").MetadataToken ? 8 : 0)
            | (m != typeof(B).GetMethod("Pass") ? 16 : 0);
    }

    public static int Local(int x)
    {
        var m = typeof(LocalChild).GetMethod("Pass");
        return (m.DeclaringType == typeof(B) ? 1 : 0)
            | (m.ReflectedType == typeof(LocalChild) ? 2 : 0)
            | (m.Module == typeof(B).Module ? 4 : 0)
            | (m.MetadataToken == typeof(B).GetMethod("Pass").MetadataToken ? 8 : 0)
            | (m != typeof(B).GetMethod("Pass") ? 16 : 0);
    }

    public static int OtherImage(int x)
    {
        var m = typeof(Remote).GetMethod("Pass");
        return (m.DeclaringType == typeof(B) ? 1 : 0)
            | (m.ReflectedType == typeof(Remote) ? 2 : 0)
            | (m.Module == typeof(B).Module ? 4 : 0)
            | (m.MetadataToken == typeof(B).GetMethod("Pass").MetadataToken ? 8 : 0)
            | (m != typeof(B).GetMethod("Pass") ? 16 : 0);
    }

    public static int GenericBranch(int x)
    {
        var m = typeof(G).GetMethod("Pass");
        return (m.DeclaringType == typeof(B) ? 1 : 0)
            | (m.ReflectedType == typeof(G) ? 2 : 0)
            | (m.Module == typeof(B).Module ? 4 : 0)
            | (m.MetadataToken == typeof(B).GetMethod("Pass").MetadataToken ? 8 : 0)
            | (m != typeof(B).GetMethod("Pass") ? 16 : 0);
    }

    public static int ForeignBranch(int x)
    {
        var m = typeof(RemoteGeneric<int>).GetMethod("Pass");
        return (m.DeclaringType == typeof(B) ? 1 : 0)
            | (m.ReflectedType == typeof(RemoteGeneric<int>) ? 2 : 0)
            | (m.Module == typeof(B).Module ? 4 : 0)
            | (m.MetadataToken == typeof(B).GetMethod("Pass").MetadataToken ? 8 : 0)
            | (m != typeof(B).GetMethod("Pass") ? 16 : 0);
    }

    public static int Layer(int x)
    {
        var m = typeof(LocalLayer).GetMethod("Pass");
        return (m.DeclaringType == typeof(B) ? 1 : 0)
            | (m.ReflectedType == typeof(LocalLayer) ? 2 : 0)
            | (m.Module == typeof(B).Module ? 4 : 0)
            | (m.MetadataToken == typeof(B).GetMethod("Pass").MetadataToken ? 8 : 0)
            | (m != typeof(B).GetMethod("Pass") ? 16 : 0);
    }

    public static int FaultTarget(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return Hash(ex.TargetSite.DeclaringType.Name); }
    }

    public static int FaultTypeDef(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return ex.TargetSite.DeclaringType.IsGenericTypeDefinition ? 1 : 0; }
    }

    public static int FaultOpen(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return ex.TargetSite.DeclaringType == typeof(Shared.Parent<>) ? 1 : 0; }
    }

    public static int FaultToken(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return ex.TargetSite.DeclaringType.MetadataToken ^ x; }
    }

    public static int FaultReflected(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return ex.TargetSite.ReflectedType == ex.TargetSite.DeclaringType ? 1 : 0; }
    }

    public static int FaultSite(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return ex.TargetSite.MetadataToken ^ x; }
    }

    public static int FaultName(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return Hash(new StackTrace(ex).GetFrame(0).GetMethod().DeclaringType.FullName); }
    }

    public static int FaultSame(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return new StackTrace(ex).GetFrame(0).GetMethod() == ex.TargetSite ? 1 : 0; }
    }

    public static int FaultClosed(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return ex.TargetSite.DeclaringType == typeof(B) ? 1 : 0; }
    }

    public static int FaultModule(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return Hash(ex.TargetSite.DeclaringType.Module.Name); }
    }

    public static int FaultFrame(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return ex.TargetSite == typeof(Shared.Parent<>).GetMethod("Fail") ? x : -2; }
    }

    public static int FaultDefinition(int x)
    {
        try { return new B().Fail(x); }
        catch (Exception ex) { return ex.TargetSite.HasSameMetadataDefinitionAs(typeof(B).GetMethod("Fail")) ? x : -1; }
    }

    public static int BindThroughChild(int x)
    {
        var method = typeof(LocalChild).GetMethod("Pass");
        return method.CreateDelegate<Func<int, int>>(new LocalChild())(x);
    }

    public static int BaseName(int x)
    {
        var method = typeof(Deep).GetMethod("Pass");
        return Hash(method.DeclaringType.FullName) ^ Hash(method.ReflectedType.Name);
    }

    public static int BaseLookup(int x)
    {
        var method = typeof(Deep).GetMethod("Pass");
        return method.DeclaringType.GetMethod("Pass").MetadataToken ^ x;
    }

    public static int Open(int x)
    {
        var m = typeof(Shared.Parent<>).GetMethod("Pass");
        return m.DeclaringType == typeof(Shared.Parent<>) ? m.MetadataToken ^ x : -2;
    }

    public static int Hidden(int x)
    {
        try
        {
            var m = typeof(Shadow).GetMethod("Pass");
            return m.DeclaringType == typeof(Shadow) ? m.MetadataToken ^ x : -2;
        }
        catch (AmbiguousMatchException) { return -1; }
    }

    public static int Ambiguous(int x)
    {
        try { return typeof(Overload).GetMethod("Pass").MetadataToken; }
        catch (AmbiguousMatchException) { return x; }
    }

    public static int StraightType(int x)
    {
        var m = typeof(Straight).GetMethod("Echo");
        return m.DeclaringType == typeof(Shared.Plain) && m.ReflectedType == typeof(Straight)
            ? m.MetadataToken ^ x : -2;
    }

    public static int Bound(int x)
    {
        var method = typeof(B).GetMethod("Pass");
        return method.DeclaringType == typeof(B) && method.ReflectedType == typeof(B)
            ? method.CreateDelegate<Func<int, int>>(new B())(x) : -1;
    }

    public static int LocalBound(int x)
    {
        var method = typeof(LocalChild).GetMethod("Pass");
        return method.DeclaringType == typeof(B) && method.ReflectedType == typeof(LocalChild)
            ? method.CreateDelegate<Func<int, int>>(new LocalChild())(x) : -1;
    }

    public static int DelegateView(int x)
    {
        var method = typeof(LocalChild).GetMethod("Pass");
        var action = method.CreateDelegate<Func<int, int>>(new LocalChild());
        return (action.Method.DeclaringType == typeof(B) ? 1 : 0)
            | (action.Method.ReflectedType == typeof(B) ? 2 : 0)
            | (action.Method == method ? 4 : 0);
    }

    public static int SwapArguments(int x)
    {
        var method = typeof(Map<int, string>).GetMethod("Other");
        return (method.DeclaringType == typeof(Shared.Pair<string, int>) ? 1 : 0)
            | (method.ReflectedType == typeof(Map<int, string>) ? 2 : 0)
            | (method.MetadataToken == typeof(Shared.Pair<int, string>).GetMethod("Other").MetadataToken ? 4 : 0)
            | (method.Module == typeof(B).Module ? 8 : 0);
    }

    public static int SwappedName(int x)
    {
        var method = typeof(Map<int, string>).GetMethod("Other");
        return Hash(method.DeclaringType.FullName) ^ x;
    }

    public static int OtherImageToken(int x)
    {
        var first = typeof(B).GetMethod("Pass");
        var second = typeof(W).GetMethod("Pass");
        return (first.MetadataToken == second.MetadataToken ? 1 : 0)
            | (first.Module != second.Module ? 2 : 0)
            | (first.DeclaringType != second.DeclaringType ? 4 : 0)
            | (first != second ? 8 : 0);
    }

    public static int Recover(int x) => unchecked(x * 5 + 97);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception("runtime version");
        foreach (var method in typeof(Probe).GetMethods(BindingFlags.Static | BindingFlags.Public))
        {
            if (method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("Probe\t" + method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}
