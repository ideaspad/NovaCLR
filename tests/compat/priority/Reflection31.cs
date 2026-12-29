#pragma warning disable CA1416, CS0618
using System;
using System.ComponentModel;
using System.ComponentModel.DataAnnotations;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Microsoft.VisualBasic;

public static class Reflection31Cases
{
    public static int CompilerInfo(int x)
    {
        _ = new AsyncStateMachineAttribute(typeof(int));
        _ = new AsyncIteratorStateMachineAttribute(typeof(string));
        _ = new CppInlineNamespaceAttribute("detail");
        var info = new RequiredAttributeAttribute(typeof(object));
        return x ^ (info.RequiredContract == typeof(object) ? 13 : 0);
    }

    public static int FixedLimit(int x)
    {
        try { return new VBFixedStringAttribute(x < 0 ? 32767 : x == 0 ? 32768 : 1024).Length; }
        catch (ArgumentException) { return -2; }
    }

    public static int ArrayLimit(int x)
    {
        try { return new VBFixedArrayAttribute(x < 0 ? 65536 : x == 0 ? int.MaxValue : 1, 3).Length; }
        catch (ArgumentException) { return -2; }
        catch (OverflowException) { return -3; }
    }

    public static int ImportMetadata(int x)
    {
        _ = new UnmanagedCallConvAttribute();
        _ = new UnmanagedCallersOnlyAttribute();
        var info = new LibraryImportAttribute("component");
        if (x > 0) info.StringMarshallingCustomType = typeof(int);
        return x ^ (info.StringMarshallingCustomType == typeof(int) ? 17 : 0);
    }

    public static int Bindings(int x)
    {
        var a = new BindableAttribute((BindableSupport)x);
        var b = new BindableAttribute((BindableSupport)x, BindingDirection.TwoWay);
        var c = new BindableAttribute(x > 0, (BindingDirection)x);
        var d = new ListBindableAttribute((BindableSupport)x);
        var e = new BindableAttribute(BindableSupport.Default);
        return (a.Bindable ? 1 : 0) | (b.Bindable ? 2 : 0) | (c.Bindable ? 4 : 0)
               | (d.ListBindable ? 8 : 0) | (e.Bindable ? 16 : 0)
               | ((int)a.Direction << 5) | ((int)b.Direction << 7) | ((int)c.Direction << 10);
    }

    public static int FixedText(int x)
    {
        try { return new VBFixedStringAttribute(x).Length; }
        catch (ArgumentOutOfRangeException) { return -1; }
        catch (ArgumentException) { return -2; }
    }

    public static int FixedArray(int x)
    {
        try { return new VBFixedArrayAttribute(x).Length; }
        catch (ArgumentOutOfRangeException) { return -1; }
        catch (ArgumentException) { return -2; }
        catch (OverflowException) { return -3; }
    }

    public static int FixedMatrix(int x)
    {
        try { return new VBFixedArrayAttribute(2, x).Length; }
        catch (ArgumentOutOfRangeException) { return -1; }
        catch (ArgumentException) { return -2; }
        catch (OverflowException) { return -3; }
    }

    public static int ValidationMetadata(int x)
    {
        _ = new Base64StringAttribute();
        _ = new CreditCardAttribute();
        _ = new EmailAddressAttribute();
        _ = new PhoneAttribute();
        _ = new UrlAttribute();
        return x;
    }
}
