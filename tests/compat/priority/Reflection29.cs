using System;
using System.ComponentModel.DataAnnotations;
using System.ComponentModel.DataAnnotations.Schema;
using System.Runtime.CompilerServices;
using System.Text.Json.Serialization;

public static class Reflection29Cases
{
    private sealed class Nested { }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Fail() => throw new Exception();

    public static int MethodIdentity(int x)
    {
        try { Fail(); }
        catch (Exception e)
        {
            var site = e.TargetSite!;
            return x ^ (int)site.MemberType ^ (site.MetadataToken >> 16)
                     ^ (site.IsCollectible ? 1 : 0)
                     ^ (site.DeclaringType == typeof(Reflection29Cases) ? 2 : 0)
                     ^ (site.ReflectedType == site.DeclaringType ? 4 : 0);
        }
        return -1;
    }

    public static int LocalIdentity(int x)
    {
        Type type = x < 0 ? typeof(Nested) : typeof(Reflection29Cases);
        return x ^ (int)type.MemberType ^ (type.MetadataToken >> 16)
                 ^ (type.IsCollectible ? 1 : 0)
                 ^ (type.DeclaringType == typeof(Reflection29Cases) ? 2 : 0)
                 ^ (type.ReflectedType == type.DeclaringType ? 4 : 0)
                 ^ (type.MetadataToken == typeof(Nested).MetadataToken ? 8 : 0);
    }

    public static int ExternalIdentity(int x)
    {
        Type type = x < 0 ? typeof(int) : typeof(object);
        return x ^ (int)type.MemberType ^ (type.IsCollectible ? 1 : 0)
                 ^ (type.DeclaringType == null ? 2 : 0) ^ (type.ReflectedType == null ? 4 : 0);
    }

    public static int Names(int x)
    {
        var display = new DisplayAttribute { Name = "entry", GroupName = "group", Prompt = "prompt" };
        if (x < 0) display.ShortName = "short";
        if (x > 0) display.Description = "detail";
        return x ^ (display.GetName() == "entry" ? 1 : 0)
                 ^ (display.GetDescription() == "detail" ? 2 : 0)
                 ^ (display.GetShortName() == "entry" ? 4 : 0)
                 ^ (display.GetGroupName() == "group" ? 8 : 0)
                 ^ (display.GetPrompt() == "prompt" ? 16 : 0);
    }

    private static string Label(int x) => x < 0 ? null : x == 0 ? "\u2003\t" : " field ";

    public static int ColumnInfo(int x)
    {
        var column = new ColumnAttribute();
        int initial = column.Order;
        try
        {
            column.Order = x;
            column.TypeName = Label(x);
        }
        catch (ArgumentNullException) { return x ^ initial ^ 11; }
        catch (ArgumentOutOfRangeException) { return x ^ initial ^ 21; }
        catch (ArgumentException) { return x ^ initial ^ column.Order ^ 31; }
        return initial ^ column.Order ^ (column.TypeName == Label(x) ? 41 : 0);
    }

    public static int SchemaName(int x)
    {
        var table = new TableAttribute("table") { Schema = "schema" };
        try { table.Schema = Label(x); }
        catch (ArgumentNullException) { return x ^ (table.Schema == "schema" ? 1 : 0); }
        catch (ArgumentException) { return x ^ (table.Schema == "schema" ? 2 : 0); }
        return x ^ (table.Name == "table" ? 4 : 0) ^ (table.Schema == Label(x) ? 8 : 0);
    }

    public static int ColumnName(int x)
    {
        try { return new ColumnAttribute(Label(x)).Name.Length ^ x; }
        catch (ArgumentNullException) { return x ^ 11; }
        catch (ArgumentException) { return x ^ 12; }
    }

    public static int Keys(int x)
    {
        var related = new InversePropertyAttribute("related");
        try
        {
            var key = new ForeignKeyAttribute(Label(x));
            return key.Name.Length ^ related.Property.Length ^ x;
        }
        catch (ArgumentNullException) { return x ^ 21; }
        catch (ArgumentException) { return x ^ 22; }
    }

    public static int JsonDeclarations(int x)
    {
        var converter = new JsonConverterAttribute(typeof(int));
        var first = new JsonDerivedTypeAttribute(typeof(string));
        var second = new JsonDerivedTypeAttribute(typeof(int), x);
        var third = new JsonDerivedTypeAttribute(typeof(object), "mode");
        return x ^ (converter.ConverterType == typeof(int) ? 1 : 0)
                 ^ (first.DerivedType == typeof(string) ? 2 : 0)
                 ^ (second.DerivedType == typeof(int) ? 4 : 0)
                 ^ (third.DerivedType == typeof(object) ? 8 : 0);
    }

    public static int Placeholder(int x)
    {
        var format = new DisplayFormatAttribute();
        if (x != 0) format.NullDisplayText = "redacted";
        return x ^ (format.GetNullDisplayText() == "redacted" ? 7 : 0);
    }

    public static int ColumnType(int x)
    {
        var column = new ColumnAttribute("column") { TypeName = "int" };
        try { column.TypeName = Label(x); }
        catch (ArgumentNullException) { return x ^ (column.TypeName == "int" ? 1 : 0); }
        catch (ArgumentException) { return x ^ (column.TypeName == "int" ? 2 : 0); }
        return x ^ (column.TypeName == Label(x) ? 8 : 0);
    }

    public static int TableName(int x)
    {
        try { return new TableAttribute(Label(x)).Name.Length ^ x; }
        catch (ArgumentNullException) { return x ^ 31; }
        catch (ArgumentException) { return x ^ 32; }
    }

    public static int InverseName(int x)
    {
        try { return new InversePropertyAttribute(Label(x)).Property.Length ^ x; }
        catch (ArgumentNullException) { return x ^ 41; }
        catch (ArgumentException) { return x ^ 42; }
    }
}
