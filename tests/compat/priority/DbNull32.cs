#nullable disable
using System;
using I = Microsoft.VisualBasic.Information;
using Versioned = Microsoft.VisualBasic.CompilerServices.Versioned;
using C = Microsoft.VisualBasic.CompilerServices.Conversions;

public static class DbNull32Cases
{
    public static int StaticValues(int x)
    {
        object value = DBNull.Value;
        object other = Convert.DBNull;
        return x + (ReferenceEquals(value, other) ? 1 : 0) + (ReferenceEquals(DBNull.Value, value) ? 2 : 0)
            + (Convert.IsDBNull(value) ? 4 : 0) + (I.IsDBNull(other) ? 8 : 0)
            + (int)Convert.GetTypeCode(other) + (int)DBNull.Value.GetTypeCode();
    }

    public static int Values(int x)
    {
        object value = x == 0 ? null : x < 0 ? DBNull.Value : x;
        return (Convert.IsDBNull(value) ? 1 : 0) + (I.IsDBNull(value) ? 2 : 0)
            + (I.IsNothing(value) ? 4 : 0) + (I.IsReference(value) ? 8 : 0)
            + 31 * (int)Convert.GetTypeCode(value) + 11 * (int)I.VarType(value);
    }

    public static int Basic(int x)
    {
        object value = DBNull.Value;
        return x + (I.IsNumeric(value) ? 1 : 0) + (I.IsError(value) ? 2 : 0)
            + (I.IsArray(value) ? 4 : 0) + (I.TypeName(value) == "DBNull" ? 8 : 0)
            + (Versioned.TypeName(value) == "DBNull" ? 16 : 0) + (Versioned.IsNumeric(value) ? 32 : 0);
    }

    public static int Text(int x)
    {
        object value = Convert.DBNull;
        return x + DBNull.Value.ToString().Length + DBNull.Value.ToString(null).Length
            + value.ToString().Length + Convert.ToString(value).Length;
    }

    public static int Conversions(int x)
    {
        object value = DBNull.Value;
        try { return Convert.ToInt32(value); }
        catch (InvalidCastException) { x += 7; }
        try { return C.ToInteger(value); }
        catch (InvalidCastException) { x += 11; }
        try { return C.ToString(value).Length; }
        catch (InvalidCastException) { return x + 31; }
    }

    public static int IdentityAfterCollection(int x)
    {
        object value = Convert.DBNull;
        object[] array = { value, x, null, "", new object() };
        GC.Collect();
        int hash = 17;
        for (int i = 0; i < array.Length; ++i)
            hash = hash * 31 + (I.IsDBNull(array[i]) ? 1 : 0) + (Convert.IsDBNull(array[i]) ? 2 : 0);
        return hash + (ReferenceEquals(DBNull.Value, array[0]) ? 8 : 0);
    }

    public static int ChangeType(int x)
    {
        object value = Convert.DBNull;
        object preserved = Convert.ChangeType(value, TypeCode.Object);
        object text = Convert.ChangeType(value, TypeCode.String);
        int result = (ReferenceEquals(value, preserved) ? 1 : 0) + (ReferenceEquals(text, "") ? 2 : 0);
        try { return ReferenceEquals(Convert.ChangeType(value, TypeCode.DBNull), value) ? 3 : 5; }
        catch (InvalidCastException) { return x + 31 + result; }
    }

    public static int CollectionWithoutAliases(int x)
    {
        if (!I.IsDBNull(Convert.DBNull)) return -1;
        GC.Collect();
        object plain = new object();
        object boxed = x;
        object value = DBNull.Value;
        GC.Collect();
        return x + (ReferenceEquals(plain, value) ? 1 : 0) + (ReferenceEquals(boxed, value) ? 2 : 0)
            + (ReferenceEquals(Convert.DBNull, value) ? 4 : 0) + Convert.ToString(value).Length
            + (I.IsDBNull(plain) ? 8 : 0) + (int)Convert.GetTypeCode(plain);
    }

    public static int NullVersusEmpty(int x)
    {
        object a = null;
        object b = "";
        object c = false;
        object d = DBNull.Value;
        int result = (I.IsDBNull(a) ? 1 : 0) + (I.IsDBNull(b) ? 2 : 0) + (I.IsDBNull(c) ? 4 : 0)
            + (I.IsDBNull(d) ? 8 : 0) + (Convert.IsDBNull(a) ? 16 : 0) + (Convert.IsDBNull(b) ? 32 : 0)
            + (Convert.IsDBNull(c) ? 64 : 0) + (Convert.IsDBNull(d) ? 128 : 0);
        return x + result;
    }

    public static int ConvertIntegral(int x)
    {
        try { return Convert.ToBoolean(DBNull.Value) ? 1 : 2; }
        catch (InvalidCastException) { x += 7; }
        try { return Convert.ToByte(Convert.DBNull); }
        catch (InvalidCastException) { x += 13; }
        try { return C.ToBoolean(Convert.DBNull) ? 9 : 5; }
        catch (InvalidCastException) { return x + 23; }
    }
}
