using System;
using System.Diagnostics;
using System.Runtime.ExceptionServices;
using Branch;
using Foundation;

public sealed class Local : Parent
{
    public int More;
    public Local(string text, Exception cause) : base(text, cause) { }
}

public static class Entry
{
    public static int Direct(int x)
    {
        var inner = new InvalidOperationException("anchor");
        var leaf = new Terminal("outer", inner) { Value = x, Code = 7, Detail = 19 };
        try { throw leaf; }
        catch (Sibling) { return -102; }
        catch (Parent e) when (e.InnerException == inner)
        {
            return e == leaf && e.Message == "outer" && e.GetBaseException() == inner &&
                inner.Message == "anchor" && leaf.Code == 7 ? e.Value ^ leaf.Detail : -103;
        }
    }

    public static int Overloads(int x)
    {
        var plain = new Remote();
        var message = new Terminal("single");
        try { throw message; }
        catch (Remote e)
        {
            return e == message && e.Message == "single" && e.InnerException == null && plain != message &&
                plain.InnerException == null && plain.Code == 0 && plain.Value == 0 ? x ^ 29 : -104;
        }
    }

    public static int Restore(int x)
    {
        try { return Worker.Fire(x); }
        catch (Sibling) { return -105; }
        catch (Parent e) when (e.InnerException != null)
        {
            var saved = ExceptionDispatchInfo.Capture(e);
            var cause = e.InnerException;
            e.Value ^= 32;
            try { saved.Throw(); }
            catch (Local) { return -106; }
            catch (Terminal leaf) when (leaf.InnerException == cause)
            {
                return leaf == e && leaf.Source == "TreeChildren" && leaf.TargetSite.Name == "Fire" &&
                    leaf.Message == "remote" && cause.Message == "seed" && leaf.GetBaseException() == cause &&
                    leaf.Code == 11 && leaf.Detail == 23 ? leaf.Value : -107;
            }
            return -108;
        }
    }

    public static int LocalLeaf(int x)
    {
        var inner = new Exception("start");
        var remote = new Remote("middle", inner) { Value = x };
        try { throw new Local("local", remote) { Value = 31, More = 37 }; }
        catch (Remote) { return -109; }
        catch (Parent e) when (e.InnerException == remote)
        {
            return e is Local leaf && leaf.More == 37 && leaf.GetBaseException() == inner &&
                remote.InnerException == inner && remote.Message == "middle" && leaf.Message == "local"
                ? remote.Value ^ e.Value : -110;
        }
    }

    public static int Distinct(int x)
    {
        var sibling = new Sibling("sibling", null) { Value = x, Code = 41 };
        var remote = new Terminal("remote", sibling) { Value = 43, Code = 47 };
        try { throw sibling; }
        catch (Remote) { return -111; }
        catch (Parent e)
        {
            return e == sibling && e == remote.InnerException && remote.Value == 43 && remote.Code == 47
                ? e.Value ^ sibling.Code : -112;
        }
    }

    public static int Survive(int x)
    {
        ExceptionDispatchInfo saved;
        try { return Worker.Fire(x); }
        catch (Parent e) { saved = ExceptionDispatchInfo.Capture(e); }
        GC.Collect();
        try { saved.Throw(); }
        catch (Terminal leaf)
        {
            return leaf.Source == "TreeChildren" && leaf.TargetSite.Name == "Fire" &&
                leaf.InnerException.Message == "seed" && leaf.Message == "remote" &&
                leaf.Code == 11 && leaf.Detail == 23 ? leaf.Value ^ 64 : -113;
        }
        return -114;
    }

    private static Exception last;

    private static void Write(string name, Converter<int, int> action)
    {
        Console.Write("Entry\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
        {
            last = null;
            Console.Write("\t" + action(x));
            if (last == null) throw new Exception(name);
            foreach (var frame in new StackTrace(last).GetFrames())
            {
                var method = frame.GetMethod();
                Console.Error.WriteLine(string.Join("\t", "Frame", name, x, method.Module.Name,
                    method.MetadataToken.ToString("X8"), method.Name, frame.GetILOffset()));
            }
        }
        Console.WriteLine();
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        foreach (var type in new[] { typeof(Parent), typeof(Sibling), typeof(Remote), typeof(Terminal),
                                     typeof(Worker), typeof(Local), typeof(Entry) })
        {
            Console.Error.WriteLine(string.Join("\t", "Type", type.Module.Name, type.MetadataToken.ToString("X8"),
                type.FullName, type.BaseType.Module.Name, type.BaseType.MetadataToken.ToString("X8")));
            const System.Reflection.BindingFlags flags = System.Reflection.BindingFlags.DeclaredOnly |
                System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Static |
                System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Public;
            foreach (var member in type.GetMembers(flags))
            {
                if (member is not System.Reflection.MethodBase method || method.GetMethodBody() == null) continue;
                Console.Error.WriteLine(string.Join("\t", "Body", type.Module.Name, type.Module.ModuleVersionId,
                    type.FullName, method.Name, method.MetadataToken.ToString("X8"),
                    Convert.ToHexString(type.Module.ResolveSignature(method.MetadataToken)),
                    Convert.ToHexString(method.GetMethodBody().GetILAsByteArray())));
            }
        }
        AppDomain.CurrentDomain.FirstChanceException += (_, data) => last = data.Exception;
        Write(nameof(Direct), Direct);
        Write(nameof(Overloads), Overloads);
        Write(nameof(Restore), Restore);
        Write(nameof(LocalLeaf), LocalLeaf);
        Write(nameof(Distinct), Distinct);
        Write(nameof(Survive), Survive);
    }
}
