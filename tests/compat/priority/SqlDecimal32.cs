using System;
using System.Data.SqlTypes;

public static class SqlDecimal32Cases
{
    private static int Bit(bool b) => b ? 1 : 0;

    private static int Fold(string text)
    {
        int checksum = text.Length;
        for (int i = 0; i < text.Length; i++) checksum = unchecked(checksum * 31 + text[i]);
        return checksum;
    }

    public static int Precision(int x)
    {
        var a = SqlDecimal.Parse(x < 0 ? " -000000.00000002500 " : "+00123.40000");
        var b = new SqlDecimal(x);
        var c = new SqlDecimal((long)x * 900000001);
        return a.Precision + 100 * a.Scale + 10000 * Bit(a.IsPositive)
            + 100000 * b.Precision + 10000000 * c.Precision + Fold(c.ToSqlString().Value);
    }

    public static int Fields(int x)
    {
        var a = x >= 0 ? SqlDecimal.MaxValue : SqlDecimal.MinValue;
        return Fold(a.ToSqlString().Value) + a.Precision + 10 * a.Scale
            + SqlDecimal.MaxPrecision * 100 + SqlDecimal.MaxScale * 10000;
    }

    public static int Words(int x)
    {
        var a = new SqlDecimal(38, 14, x >= 0, x, 2020, -1, 70000000);
        int[] copy = a.Data;
        var b = new SqlDecimal(a.Precision, a.Scale, a.IsPositive, copy);
        copy[2] = 123;
        return Fold(b.ToSqlString().Value) + a.Data[2] + b.Data[0] + copy.Length
            + Bit(a.Equals(b)) + a.Data[3];
    }

    public static int Bytes(int x)
    {
        var a = SqlDecimal.Parse(x < 0 ? "-12345678901234567890123456789012345678" : "38264.1250");
        byte[] bytes = a.BinData;
        int result = 1;
        for (int i = 0; i < bytes.Length; i++) result = unchecked(19 * result + bytes[i]);
        bytes[0] = 0;
        return result + a.BinData[0];
    }

    public static int FromDecimal(int x)
    {
        var a = new SqlDecimal(x + 0.1250m);
        SqlDecimal b = x - 0.0300m;
        return Fold(a.ToSqlString().Value) + (int)(a.Value / 4) + (int)((decimal)b / 7);
    }

    public static int FromDouble(int x)
    {
        var a = new SqlDecimal(x < 0 ? -123.456 : 0.125);
        var b = (SqlDecimal)(x / 4.0);
        SqlDecimal c = (long)x * 122;
        return Fold(a.ToSqlString().Value) ^ Fold(b.ToSqlString().Value)
            ^ c.Precision ^ (int)(a.ToDouble() * 1000);
    }

    public static int AddSubtract(int x)
    {
        var a = SqlDecimal.Parse(x > 0 ? "60000000000000000000000000000000000001" :
                                          "-123456789012345678901234567890.00000004");
        var b = SqlDecimal.Parse(x < 0 ? "-234.56789" : "1.9999999999");
        var plus = a + b;
        var minus = a - b;
        return Fold(plus.ToSqlString().Value) + Fold(minus.ToSqlString().Value)
            + plus.Precision + 40 * minus.Scale
            + 1600 * Bit(SqlDecimal.Add(a, b).Equals(plus))
            + 3200 * Bit(SqlDecimal.Subtract(a, b).Equals(minus));
    }

    public static int Multiply(int x)
    {
        var a = SqlDecimal.Parse("0.12345678901234567890123456789012345678");
        var b = SqlDecimal.Parse(x < 0 ? "-2.00" : "0.98765432109876543210987654321098765432");
        var product = a * b;
        return Fold(product.ToSqlString().Value) + product.Scale + product.Precision * 40
            + 1600 * Bit(SqlDecimal.Multiply(a, b).Equals(product));
    }

    public static int Divide(int x)
    {
        var a = SqlDecimal.Parse(x < 0 ? "-123.456" : "0.12345678901234567890123456789012345678");
        var b = SqlDecimal.Parse(x < 0 ? "7.89" : "0.1");
        var quotient = a / b;
        return Fold(quotient.ToSqlString().Value) + quotient.Scale + quotient.Precision * 40
            + 1600 * Bit(SqlDecimal.Divide(a, b).Equals(quotient));
    }

    public static int Order(int x)
    {
        var a = new SqlDecimal(x);
        var b = SqlDecimal.Parse("1.000");
        return Bit((a == b).Value) + 2 * Bit((a != b).Value) + 4 * Bit((a < b).Value)
            + 8 * Bit((a > b).Value) + 16 * Bit((a <= b).Value) + 32 * Bit((a >= b).Value)
            + 64 * a.CompareTo(b) + 256 * Bit(b.Equals(a));
    }

    public static int NamedOrder(int x)
    {
        var a = SqlDecimal.Parse(x < 0 ? "-0.00000000000000000000000000000000000001" : "0.0000");
        var b = new SqlDecimal(0);
        return Bit(SqlDecimal.Equals(a, b).Value) + 2 * Bit(SqlDecimal.NotEquals(a, b).Value)
            + 4 * Bit(SqlDecimal.LessThan(a, b).Value) + 8 * Bit(SqlDecimal.GreaterThan(a, b).Value)
            + 16 * Bit(SqlDecimal.LessThanOrEqual(a, b).Value)
            + 32 * Bit(SqlDecimal.GreaterThanOrEqual(a, b).Value);
    }

    public static int Nulls(int x)
    {
        SqlDecimal a = default;
        var b = SqlDecimal.Null;
        var c = new SqlDecimal(x);
        return Bit(a.IsNull) + 2 * Bit(b.Equals(a)) + 4 * Bit((c == b).IsNull)
            + 8 * Bit((b + c).IsNull) + 16 * Bit((c / a).IsNull) + 32 * c.CompareTo(b)
            + 64 * Bit(SqlDecimal.Parse("Null").IsNull) + 128 * Bit(b.ToSqlBoolean().IsNull)
            + 256 * Bit(SqlDecimal.Sign(b).IsNull) + 512 * Bit(SqlString.Null.ToSqlDecimal().IsNull);
    }

    public static int Rounding(int x)
    {
        var a = SqlDecimal.Parse(x > 0 ? "99.9950" : "-125.555");
        var r = SqlDecimal.Round(a, x < 0 ? -1 : 2);
        var t = SqlDecimal.Truncate(a, x < 0 ? -1 : 2);
        return Fold(r.ToSqlString().Value) + Fold(t.ToSqlString().Value)
            + r.Scale + t.Precision * 40;
    }

    public static int Integral(int x)
    {
        var a = SqlDecimal.Parse(x >= 0 ? "0.999" : "-2.75");
        var floor = SqlDecimal.Floor(a);
        var ceil = SqlDecimal.Ceiling(a);
        return floor.ToSqlInt32().Value + 10 * ceil.ToSqlInt32().Value
            + 100 * floor.Precision + 10000 * ceil.Scale
            + 100000 * SqlDecimal.Sign(-a).Value + (int)(SqlDecimal.Abs(a).Value * 10000);
    }

    public static int AdjustScale(int x)
    {
        var a = SqlDecimal.Parse(x >= 0 ? "1.23995" : "-0.006");
        var b = SqlDecimal.AdjustScale(a, -1, x > 0);
        var c = SqlDecimal.AdjustScale(a, 4, false);
        var d = SqlDecimal.ConvertToPrecScale(a, 12, 2);
        return Fold(b.ToSqlString().Value) + Fold(c.ToSqlString().Value) + Fold(d.ToSqlString().Value)
            + d.Precision + 40 * b.Precision + 1600 * c.Precision;
    }

    public static int Power(int x)
    {
        var a = SqlDecimal.Parse(x >= 0 ? "1.2500" : "-3.50");
        var b = SqlDecimal.Power(a, 3.0);
        return b.Precision * 100 + b.Scale + Fold(b.ToSqlString().Value);
    }

    public static int FromIntegers(int x)
    {
        var a = new SqlBoolean(x < 0);
        var b = new SqlByte((byte)x);
        var c = new SqlInt16((short)x);
        var d = new SqlInt32(x);
        var e = new SqlInt64(x * 123456789L);
        SqlDecimal one = (SqlDecimal)a, two = b, three = c, four = d, five = e;
        return Bit(one.Equals(a.ToSqlDecimal())) + 2 * Bit(two.Equals(b.ToSqlDecimal()))
            + 4 * Bit(three.Equals(c.ToSqlDecimal())) + 8 * Bit(four.Equals(d.ToSqlDecimal()))
            + 16 * Bit(five.Equals(e.ToSqlDecimal())) + Fold((one + two + three + four + five).ToSqlString().Value);
    }

    public static int FromScalars(int x)
    {
        var a = new SqlDouble(x / 17.0);
        var b = new SqlSingle(x / 7.0f);
        var c = new SqlString(x >= 0 ? "1.002" : "-0.010");
        var d = new SqlMoney(x);
        SqlDecimal one = (SqlDecimal)a, two = (SqlDecimal)b, three = (SqlDecimal)c, four = d;
        return Bit(one.Equals(a.ToSqlDecimal())) + 2 * Bit(two.Equals(b.ToSqlDecimal()))
            + 4 * Bit(three.Equals(c.ToSqlDecimal())) + 8 * Bit(four.Equals(d.ToSqlDecimal()))
            + Fold((one + two + three + four).ToSqlString().Value);
    }

    public static int ToIntegers(int x)
    {
        var a = SqlDecimal.Parse(x < 0 ? "1.50" : "241.999");
        var b = SqlDecimal.Parse(x < 0 ? "-32766.501" : "0.0000");
        return Bit(b.ToSqlBoolean().Value) + 3 * a.ToSqlByte().Value + 1000 * b.ToSqlInt16().Value
            + b.ToSqlInt32().Value - 100000 * (int)a.ToSqlInt64().Value;
    }

    public static int ToExplicitIntegers(int x)
    {
        var a = SqlDecimal.Parse(x < 0 ? "0.50" : "254.999");
        var b = SqlDecimal.Parse(x < 0 ? "-15.99" : "0.0000");
        return Bit(((SqlBoolean)b).Value) + 3 * ((SqlByte)a).Value + 1000 * ((SqlInt16)b).Value
            + ((SqlInt32)b).Value - 100000 * (int)((SqlInt64)a).Value;
    }

    public static int ToScalars(int x)
    {
        var a = SqlDecimal.Parse(x < 0 ? "-3.1234567" : "41.199999");
        SqlSingle b = a;
        SqlDouble c = a;
        var d = (SqlMoney)a;
        var e = (SqlString)a;
        return (int)(b.Value * 100) + (int)(c.Value * 1000) + (int)d.ToInt64() + Fold(e.Value)
            + Bit(a.ToSqlSingle().Equals(b)) + 2 * Bit(a.ToSqlDouble().Equals(c))
            + 4 * Bit(a.ToSqlMoney().Equals(d));
    }

    public static int ArithmeticErrors(int x)
    {
        int n = x;
        var one = new SqlDecimal(1);
        var limit = SqlDecimal.MaxValue;
        try { n ^= (limit + one).Scale; }
        catch (OverflowException) { n ^= 1; }
        try { n ^= (SqlDecimal.MinValue - one).Scale; }
        catch (OverflowException) { n ^= 2; }
        try { n ^= (limit * new SqlDecimal(2)).Scale; }
        catch (OverflowException) { n ^= 4; }
        try { n ^= (limit / new SqlDecimal(3)).Scale; }
        catch (OverflowException) { n ^= 8; }
        try { n ^= (one / new SqlDecimal(0)).Scale; }
        catch (DivideByZeroException) { n ^= 16; }
        try { n ^= SqlDecimal.AdjustScale(limit, 1, true).Scale; }
        catch (OverflowException) { n ^= 32; }
        try { n ^= SqlDecimal.Round(limit, -1).Scale; }
        catch (OverflowException) { n ^= 64; }
        return n;
    }

    public static int ConversionErrors(int x)
    {
        int n = x;
        try { n ^= (int)SqlDecimal.MaxValue.Value; }
        catch (OverflowException) { n ^= 1; }
        try { n ^= SqlDecimal.Parse("255.5").ToSqlByte().Value; }
        catch (OverflowException) { n ^= 2; }
        try { n ^= SqlDecimal.Parse("2147483647.5").ToSqlInt32().Value; }
        catch (OverflowException) { n ^= 4; }
        try { n ^= SqlDecimal.Parse("-1.25e7").Scale; }
        catch (FormatException) { n ^= 8; }
        try { n ^= SqlDecimal.Parse("999999999999999999999999999999999999999").Scale; }
        catch (OverflowException) { n ^= 16; }
        try { n ^= new SqlDecimal(1, 0, true, new int[3]).Scale; }
        catch (ArgumentException) { n ^= 32; }
        try { n ^= new SqlDecimal(1, 0, true, 12, 0, 0, 0).Scale; }
        catch (OverflowException) { n ^= 64; }
        return n;
    }

    public static int SqlErrors(int x)
    {
        int n = x;
        var missing = SqlDecimal.Null;
        try { n ^= missing.Scale; }
        catch (SqlNullValueException) { n ^= 1; }
        try { n ^= (int)missing.Value; }
        catch (SqlNullValueException) { n ^= 2; }
        try { n ^= SqlDecimal.AdjustScale(new SqlDecimal(2), -1, true).Scale; }
        catch (SqlTruncateException) { n ^= 4; }
        try { n ^= SqlDecimal.ConvertToPrecScale(new SqlDecimal(120), 2, 0).Scale; }
        catch (SqlTruncateException) { n ^= 8; }
        try { n ^= new SqlDecimal(3, 4, true, 0, 0, 0, 0).Precision; }
        catch (SqlTypeException) { n ^= 16; }
        return n;
    }

    public static int ParseWindow(int x)
    {
        var a = SqlDecimal.Parse("-000000000000000001.2345678901234567890123456789012345678");
        var b = SqlDecimal.Parse("0.00000000000000000000000000000000000001");
        int n = x ^ Fold(a.ToSqlString().Value) ^ Fold(b.ToSqlString().Value);
        try { n ^= SqlDecimal.Parse("1234567890123456789012345678901234567890").Scale; }
        catch (FormatException) { n ^= 1; }
        try { n ^= SqlDecimal.Parse("1.12345678901234567890123456789012345678").Scale; }
        catch (FormatException) { n ^= 2; }
        try { n ^= SqlDecimal.Parse("1.2.3").Scale; }
        catch (FormatException) { n ^= 4; }
        return n;
    }

    public static int FloatWindow(int x)
    {
        var a = new SqlDecimal(x < 0 ? -1.005 : 0.9999999999999999);
        var b = new SqlDecimal(x < 0 ? 1.2345678901234567e37 : 1234567890123456789.0);
        var c = new SqlDecimal(double.NaN);
        int n = Fold(a.ToSqlString().Value) ^ Fold(b.ToSqlString().Value) ^ c.Scale;
        try { n ^= new SqlDecimal(double.PositiveInfinity).Precision; }
        catch (OverflowException) { n ^= 1; }
        return n;
    }

    public static int FormatValues(int x)
    {
        var a = SqlDecimal.Parse(x < 0 ? "-123456789012345678901234567890.00010000" : "0.00250");
        var b = new SqlMoney(x);
        var c = new SqlString(x > 0 ? "abc" : "Test ");
        var d = new SqlBoolean(x < 0);
        return Fold(a.ToString()) + 3 * Fold(b.ToString()) + 5 * Fold(c.ToString())
            + 7 * Fold(d.ToString()) + Fold(SqlDecimal.Null.ToString()) + Fold(SqlString.Null.ToString());
    }

    public static int FormatNumbers(int x)
    {
        var a = new SqlByte((byte)x);
        var b = new SqlInt16((short)x);
        var c = new SqlInt32(x);
        var d = new SqlInt64((long)x * 123);
        var e = new SqlSingle(x < 0 ? -12.5f : 0.125f);
        var f = new SqlDouble(x < 0 ? -1.25 : 27.125);
        return Fold(a.ToString()) + Fold(b.ToString()) + Fold(c.ToString()) + Fold(d.ToString())
            + Fold(e.ToString()) + Fold(f.ToString()) + Fold(SqlBoolean.Null.ToString());
    }
}
