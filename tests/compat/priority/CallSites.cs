#nullable disable
using System;
using System.Runtime.CompilerServices;
using System.Linq.Expressions;
using Microsoft.CSharp.RuntimeBinder;

internal sealed class LocalRuleBinder : CallSiteBinder
{
    public int Calls;

    public void Attach()
    {
        var binder = Binder.Convert(0, typeof(int), typeof(LocalRuleBinder));
        var source = CallSite<Func<CallSite, object, int>>.Create(binder);
        _ = source.Target(source, 12);
        CacheTarget(source.Target);
    }

    public override Expression Bind(object[] args,
        System.Collections.ObjectModel.ReadOnlyCollection<ParameterExpression> parameters, LabelTarget label)
    {
        Calls++;
        return Expression.Return(label, Expression.Constant(unchecked((int)args[0] + 1)));
    }
}

public static class CallSitesCases
{
    public static int LocalRule(int x)
    {
        var binder = new LocalRuleBinder();
        var site = CallSite<Func<CallSite, object, int>>.Create(binder);
        if (site.Binder != binder || site.Target(site, x) != unchecked(x + 1)) return -1;
        var second = site.Target(site, ~x);
        return binder.Calls == 1 ? second : -2;
    }

    public static int CachedRule(int x)
    {
        var binder = new LocalRuleBinder();
        var site = CallSite<Func<CallSite, object, int>>.Create(binder);
        binder.Attach();
        if (site.Target(site, ~x) != ~x || binder.Calls != 0) return -1;
        return site.Target(site, x);
    }

    public static int Polymorphic(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var binder = Binder.BinaryOperation(0, ExpressionType.Add, typeof(CallSitesCases), new[] { arg, arg });
        var site = CallSite<Func<CallSite, object, object, object>>.Create(binder);
        if ((int)site.Target(site, x, 2) != unchecked(x + 2)) return -1;
        var rule = site.Target;
        if ((string)site.Target(site, "left", "right") != "leftright") return -2;
        if ((object)rule == (object)site.Target) return -3;
        var sum = (int)site.Target(site, x, 7);
        return (object)rule == (object)site.Target ? sum : -4;
    }

    public static int CheckedAdd(int x)
    {
        dynamic value = x;
        try { return checked(value + 1); }
        catch (OverflowException) { return 77; }
    }

    public static int DynamicAdd(int x)
    {
        dynamic left = x;
        dynamic right = 9;
        return left + right;
    }

    public static int DynamicLoop(int x)
    {
        dynamic total = x;
        for (int i = 0; i < 4; i++) total = total + i;
        return total;
    }

    public static int DynamicUnary(int x)
    {
        dynamic value = x;
        return -value;
    }

    public static int DynamicLength(int x)
    {
        dynamic value = x < 0 ? "abc" : "abcdef";
        return value.Length;
    }

    public static int DynamicCheck(int x)
    {
        dynamic value = x;
        return value > 0 ? 1 : 0;
    }

    public static int Target(int x)
    {
        var binder = Binder.Convert(0, typeof(int), typeof(CallSitesCases));
        var site = CallSite<Func<CallSite, object, int>>.Create(binder);
        if (site.Binder != binder || (object)site.Target != (object)site.Update) return -1;
        if (site.Target(site, x) != x || (object)site.Target == (object)site.Update) return -2;
        var cached = site.Target;
        if (site.Update(site, ~x) != ~x || (object)site.Target != (object)cached) return -3;
        site.Target = site.Update;
        if ((object)site.Target == (object)cached) return -4;
        var result = site.Target(site, x);
        if ((object)site.Target != (object)cached) return -5;
        return result;
    }

    public static int SharedRule(int x)
    {
        var binder = Binder.Convert(0, typeof(int), typeof(CallSitesCases));
        var a = CallSite<Func<CallSite, object, int>>.Create(binder);
        var b = CallSite<Func<CallSite, object, int>>.Create(binder);
        if ((object)a.Target != (object)b.Target || a == b) return -1;
        if (a.Target(a, x) != x || b.Target(b, ~x) != ~x) return -2;
        if ((object)a.Target != (object)b.Target) return -3;
        return a.Target(a, x);
    }

    public static int RuntimeType(int x)
    {
        var binder = Binder.Convert(0, typeof(int), typeof(CallSitesCases));
        var raw = CallSite.Create(typeof(Func<CallSite, object, int>), binder);
        if (raw.Binder != binder) return -1;
        var site = (CallSite<Func<CallSite, object, int>>)raw;
        return site.Target(site, x);
    }

    public static int Hook(int x)
    {
        var binder = Binder.Convert(0, typeof(int), typeof(CallSitesCases));
        var site = CallSite<Func<CallSite, object, int>>.Create(binder);
        var result = binder.BindDelegate<Func<CallSite, object, int>>(site, new object[] { x });
        if (result != null) return -1;
        return site.Update(site, x);
    }

    public static int Label(int x)
    {
        var label = CallSiteBinder.UpdateLabel;
        if (label != CallSiteBinder.UpdateLabel || label.Name != "CallSiteBinder.UpdateLabel") return -1;
        if ((object)label.Type != (object)typeof(void)) return -2;
        var binder = (System.Dynamic.DynamicMetaObjectBinder)Binder.Convert(0, typeof(int), typeof(CallSitesCases));
        var update = (GotoExpression)binder.GetUpdateExpression(typeof(int));
        return update.Target == label ? x : -3;
    }

    private static int Pass(int value) => value;
    public static int Frame(int x)
    {
        var method = new Func<int, int>(Pass);
        return CallSiteHelpers.IsInternalFrame(method.Method) ? -1 : method(x);
    }

    public static int NoBinder(int x)
    {
        try { _ = CallSite<Func<CallSite, object, int>>.Create(null); return -1; }
        catch (ArgumentNullException) { return x; }
    }
}
