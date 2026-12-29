using System;
using System.Data.SqlTypes;

public static class Sql32Cases
{
    private static int Bit(bool value) => value ? 1 : 0;

    private static int Mix(long bits) => (int)bits ^ (int)(bits >> 32);

    public static int SqlText(int v)
    {
        SqlString a = v < 0 ? "Some" : "some";
        var b = new SqlString(" Value");
        var c = new SqlString("!", 127);
        var d = new SqlString("tail", 127, SqlCompareOptions.IgnoreCase);
        int n = a.Value.Length + b.LCID + (int)c.SqlCompareOptions + d.Clone().Value.Length;
        n = n * 31 + ((string)(a + b)).Length;
        n = n * 31 + SqlString.Concat(c, b).Value.Length;
        n = n * 31 + SqlString.Add(a, c).Value.Length;
        n = n * 31 + Bit((SqlString.Null + b).IsNull);
        n = n * 31 + Bit(new SqlString(null).IsNull);
        return n * 31 + Bit(SqlString.Null.Equals(default(SqlString)));
    }

    public static int SqlOptions(int v)
    {
        int n = SqlString.IgnoreCase + SqlString.IgnoreNonSpace + SqlString.IgnoreKanaType + SqlString.IgnoreWidth;
        n = n * 31 + SqlString.BinarySort + SqlString.BinarySort2;
        n += (int)SqlString.CompareOptionsFromSqlCompareOptions(SqlCompareOptions.IgnoreCase | SqlCompareOptions.IgnoreWidth);
        try { n += (int)SqlString.CompareOptionsFromSqlCompareOptions((SqlCompareOptions)4); }
        catch (ArgumentOutOfRangeException) { n += 128; }
        return n ^ v;
    }

    public static int SqlTextCompare(int v)
    {
        var a = new SqlString(v < 0 ? "Book" : "ABC ");
        var b = new SqlString("abc");
        int n = a.CompareTo(b) + 2 * Bit(a.Equals(b));
        n = n * 31 + Bit((a == b).Value);
        n = n * 31 + Bit((a != b).Value);
        n = n * 31 + Bit((a < b).Value);
        n = n * 31 + Bit((a > b).Value);
        n = n * 31 + Bit((a <= b).Value);
        n = n * 31 + Bit((a >= b).Value);
        n = n * 31 + Bit(SqlString.Equals(a, b).Value);
        n = n * 31 + Bit(SqlString.NotEquals(a, b).Value);
        n = n * 31 + Bit(SqlString.LessThan(a, b).Value);
        n = n * 31 + Bit(SqlString.GreaterThan(a, b).Value);
        n = n * 31 + Bit(SqlString.LessThanOrEqual(a, b).Value);
        return n * 31 + Bit(SqlString.GreaterThanOrEqual(a, b).Value);
    }

    public static int SqlTextFormat(int v)
    {
        int n = 0;
        var a0 = new SqlBoolean(v < 0);
        n = n * 31 + ((SqlString)a0).Value.Length;
        n = n * 31 + a0.ToSqlString().Value[0];
        var a1 = new SqlByte((byte)v);
        n = n * 31 + ((SqlString)a1).Value.Length;
        n = n * 31 + a1.ToSqlString().Value[0];
        var a2 = new SqlInt16((short)v);
        n = n * 31 + ((SqlString)a2).Value.Length;
        n = n * 31 + a2.ToSqlString().Value[0];
        var a3 = new SqlInt32(v);
        n = n * 31 + ((SqlString)a3).Value.Length;
        n = n * 31 + a3.ToSqlString().Value[0];
        var a4 = new SqlInt64((long)v * 3);
        n = n * 31 + ((SqlString)a4).Value.Length;
        n = n * 31 + a4.ToSqlString().Value[0];
        var a5 = new SqlSingle((v & 15) / 2f);
        n = n * 31 + ((SqlString)a5).Value.Length;
        n = n * 31 + a5.ToSqlString().Value[0];
        var a6 = new SqlDouble((v & 15) / 4d);
        n = n * 31 + ((SqlString)a6).Value.Length;
        n = n * 31 + a6.ToSqlString().Value[0];
        var a7 = new SqlMoney(v < 0 ? 2.5m : -12.375m);
        n = n * 31 + ((SqlString)a7).Value.Length;
        n = n * 31 + a7.ToSqlString().Value[0];
        return n * 31 + Bit(SqlDouble.Null.ToSqlString().IsNull);
    }

    public static int SqlTextNumbers(int v)
    {
        SqlString s = v < 0 ? "0" : "27";
        int n = 0;
        n = n * 31 + Bit(((SqlBoolean)s).Value);
        n = n * 31 + Bit(s.ToSqlBoolean().Value);
        n = n * 31 + ((SqlByte)s).Value;
        n = n * 31 + s.ToSqlByte().Value;
        n = n * 31 + ((SqlInt16)s).Value;
        n = n * 31 + s.ToSqlInt16().Value;
        n = n * 31 + ((SqlInt32)s).Value;
        n = n * 31 + s.ToSqlInt32().Value;
        n = n * 31 + Mix(((SqlInt64)s).Value);
        n = n * 31 + Mix(s.ToSqlInt64().Value);
        n = n * 31 + Bits(((SqlSingle)s).Value);
        n = n * 31 + Bits(s.ToSqlSingle().Value);
        n = n * 31 + Bits(((SqlDouble)s).Value);
        n = n * 31 + Bits(s.ToSqlDouble().Value);
        n = n * 31 + Mix(((SqlMoney)s).GetTdsValue());
        n = n * 31 + Mix(s.ToSqlMoney().GetTdsValue());
        return n * 31 + Bit(SqlString.Null.ToSqlInt16().IsNull);
    }


    public static int MoneyRaw(int v)
    {
        var m = SqlMoney.FromTdsValue((long)v * 70001);
        var original = m;
        int n = Mix(m.GetTdsValue());
        n = n * 31 + Mix(m.ToInt64());
        n = n * 31 + Mix(SqlMoney.MinValue.GetTdsValue());
        n = n * 31 + Mix(SqlMoney.MaxValue.GetTdsValue());
        n = n * 31 + Mix((-SqlMoney.MinValue).GetTdsValue());
        n = n * 31 + Bits(m.ToDouble());
        n = n * 31 + Bit(m.Equals(original));
        n = n * 31 + m.CompareTo(SqlMoney.Zero);
        n = n * 31 + Bit(SqlMoney.Null.IsNull);
        return n * 31 + Bit((m * SqlMoney.Null).IsNull);
    }

    public static int MoneyNumbers(int v)
    {
        var a = new SqlMoney(v);
        var b = new SqlMoney((long)v * 10);
        var c = new SqlMoney(v / 2.0);
        var d = new SqlMoney(v < 0 ? -1.23455m : 0.00005m);
        int n = Mix(a.GetTdsValue()) + Mix(b.GetTdsValue());
        n = n * 31 + c.ToInt32();
        n = n * 31 + Mix(d.GetTdsValue());
        n = n * 31 + Mix(((SqlMoney)(long)v).GetTdsValue());
        n = n * 31 + Mix(((SqlMoney)(v / 3d)).GetTdsValue());
        n = n * 31 + Mix(((SqlMoney)1234567890.12345678901234567m).GetTdsValue());
        n = n * 31 + Bits((double)d.Value);
        n = n * 31 + Bits((double)d.ToDecimal());
        return n * 31 + Bits((double)(decimal)d);
    }

    public static int MoneyArithmetic(int v)
    {
        var a = SqlMoney.FromTdsValue(v);
        var b = SqlMoney.FromTdsValue(15000);
        int n = Mix((-a).GetTdsValue());
        n = n * 31 + Mix((a + b).GetTdsValue());
        n = n * 31 + Mix(SqlMoney.Add(a, b).GetTdsValue());
        n = n * 31 + Mix((a - b).GetTdsValue());
        n = n * 31 + Mix(SqlMoney.Subtract(a, b).GetTdsValue());
        n = n * 31 + Mix((a * b).GetTdsValue());
        n = n * 31 + Mix(SqlMoney.Multiply(a, b).GetTdsValue());
        n = n * 31 + Mix((a / b).GetTdsValue());
        n = n * 31 + Mix(SqlMoney.Divide(a, b).GetTdsValue());
        n = n * 31 + Mix((SqlMoney.MaxValue / new SqlMoney(2)).GetTdsValue());
        return n * 31 + Mix((SqlMoney.MinValue * new SqlMoney(0.5m)).GetTdsValue());
    }

    public static int MoneyCompare(int v)
    {
        var a = new SqlMoney(v);
        var b = new SqlMoney(1);
        int n = Bit((a == b).Value);
        n = n * 31 + Bit((a != b).Value);
        n = n * 31 + Bit((a < b).Value);
        n = n * 31 + Bit((a > b).Value);
        n = n * 31 + Bit((a <= b).Value);
        n = n * 31 + Bit((a >= b).Value);
        n = n * 31 + Bit(SqlMoney.Equals(a, b).Value);
        n = n * 31 + Bit(SqlMoney.NotEquals(a, b).Value);
        n = n * 31 + Bit(SqlMoney.LessThan(a, b).Value);
        n = n * 31 + Bit(SqlMoney.GreaterThan(a, b).Value);
        n = n * 31 + Bit(SqlMoney.LessThanOrEqual(a, b).Value);
        return n * 31 + Bit(SqlMoney.GreaterThanOrEqual(a, b).Value);
    }

    public static int MoneyParse(int v)
    {
        var a = SqlMoney.Parse(v < 0 ? "(1,240.00355)" : "+1.23456");
        int n = Mix(a.GetTdsValue()) + Bit(SqlMoney.Parse("Null").IsNull);
        try { n += SqlMoney.Parse("1E-2").ToInt32(); }
        catch (FormatException) { n += 2; }
        return n;
    }

    public static int MoneyFaults(int v)
    {
        int n = v;
        try { n += (SqlMoney.MaxValue + SqlMoney.FromTdsValue(1)).ToInt32(); }
        catch (OverflowException) { n++; }
        try { n += (SqlMoney.MinValue / SqlMoney.Zero).ToInt32(); }
        catch (DivideByZeroException) { n += 2; }
        try { n += (SqlMoney.MaxValue * new SqlMoney(2)).ToInt32(); }
        catch (OverflowException) { n += 4; }
        try { n += new SqlMoney(long.MaxValue).ToInt32(); }
        catch (OverflowException) { n += 8; }
        try { n += new SqlMoney(decimal.MaxValue).ToInt32(); }
        catch (OverflowException) { n += 16; }
        try { n += Mix((-SqlMoney.FromTdsValue(-922337203685477L)).GetTdsValue()); }
        catch (OverflowException) { n += 32; }
        return n;
    }

    public static int MoneyInput(int v)
    {
        int n = 0;
        var a0 = (SqlBoolean)(v < 0);
        n = n * 31 + Mix(((SqlMoney)a0).GetTdsValue());
        n = n * 31 + Mix(a0.ToSqlMoney().GetTdsValue());
        var a1 = (SqlByte)(byte)v;
        n = n * 31 + Mix(((SqlMoney)a1).GetTdsValue());
        n = n * 31 + Mix(a1.ToSqlMoney().GetTdsValue());
        var a2 = (SqlInt16)(short)v;
        n = n * 31 + Mix(((SqlMoney)a2).GetTdsValue());
        n = n * 31 + Mix(a2.ToSqlMoney().GetTdsValue());
        var a3 = (SqlInt32)v;
        n = n * 31 + Mix(((SqlMoney)a3).GetTdsValue());
        n = n * 31 + Mix(a3.ToSqlMoney().GetTdsValue());
        var a4 = (SqlInt64)(long)v;
        n = n * 31 + Mix(((SqlMoney)a4).GetTdsValue());
        n = n * 31 + Mix(a4.ToSqlMoney().GetTdsValue());
        var a5 = (SqlSingle)(v / 3f);
        n = n * 31 + Mix(((SqlMoney)a5).GetTdsValue());
        n = n * 31 + Mix(a5.ToSqlMoney().GetTdsValue());
        var a6 = (SqlDouble)(v / 7d);
        n = n * 31 + Mix(((SqlMoney)a6).GetTdsValue());
        n = n * 31 + Mix(a6.ToSqlMoney().GetTdsValue());
        return n;
    }

    public static int MoneyOutput(int v)
    {
        var m = SqlMoney.FromTdsValue(5000 + (v & 65535));
        int n = 0;
        n = n * 31 + Bit(((SqlBoolean)m).Value);
        n = n * 31 + Bit(m.ToSqlBoolean().Value);
        n = n * 31 + ((SqlByte)m).Value;
        n = n * 31 + m.ToSqlByte().Value;
        n = n * 31 + ((SqlInt16)m).Value;
        n = n * 31 + m.ToSqlInt16().Value;
        n = n * 31 + ((SqlInt32)m).Value;
        n = n * 31 + m.ToSqlInt32().Value;
        n = n * 31 + Mix(((SqlInt64)m).Value);
        n = n * 31 + Mix(m.ToSqlInt64().Value);
        n = n * 31 + Bits(((SqlSingle)m).Value);
        n = n * 31 + Bits(m.ToSqlSingle().Value);
        n = n * 31 + Bits(((SqlDouble)m).Value);
        n = n * 31 + Bits(m.ToSqlDouble().Value);
        return n;
    }

    private static int Bits(float value) => BitConverter.SingleToInt32Bits(value);
    private static int Bits(double value)
    {
        long bits = BitConverter.DoubleToInt64Bits(value);
        return (int)bits ^ (int)(bits >> 32);
    }

    public static int TruthTable(int v)
    {
        SqlBoolean b = new SqlBoolean(v);
        SqlBoolean u = SqlBoolean.Null;
        int n = Bit((b & u).IsNull) + 2 * Bit((u | b).IsTrue) + 4 * Bit((u ^ b).IsNull);
        n += 8 * Bit((SqlBoolean.False & u).IsFalse) + 16 * Bit((SqlBoolean.True | u).IsTrue);
        n += 32 * Bit((b && u).IsNull) + 64 * Bit((b || u).IsTrue);
        n += 128 * Bit((u && b).IsFalse) + 256 * Bit((u || b).IsTrue);
        n += 512 * Bit((!u).IsNull) + 1024 * Bit((u == b).IsNull);
        return n + b.ByteValue + SqlBoolean.One.ByteValue + SqlBoolean.Zero.ByteValue;
    }

    public static int SpecialValues(int v)
    {
        var value = new SqlSingle(v / 3.0);
        var copy = value;
        value = default;
        int n = Bit(value.IsNull) + Bits(copy.Value);
        n = n * 31 + Bit(SqlSingle.Null.Equals(value));
        n = n * 31 + Bit(new SqlDouble(0d).Equals(new SqlDouble(-0d)));
        n = n * 31 + Bit((SqlInt32.Null / SqlInt32.Zero).IsNull);
        n = n * 31 + Bit((SqlInt64.MaxValue + SqlInt64.Null).IsNull);
        n = n * 31 + Bit(((SqlDouble)SqlInt16.Null).IsNull);
        return n * 31 + Bit(((SqlBoolean)SqlSingle.Null).IsNull);
    }

    public static int ParseFaults(int v)
    {
        int n = v;
        try { n += SqlByte.Parse("256").Value; }
        catch (OverflowException) { n++; }
        try { n += SqlInt32.Parse("null").Value; }
        catch (FormatException) { n += 2; }
        try { n += SqlBoolean.Parse("").ByteValue; }
        catch (IndexOutOfRangeException) { n += 4; }
        try { n += Bits(SqlSingle.Parse("NaN").Value); }
        catch (OverflowException) { n += 8; }
        try { n += SqlInt16.Parse(null).Value; }
        catch (ArgumentNullException) { n += 16; }
        return n;
    }

    public static int SqlBooleanState(int v)
    {
        SqlBoolean a = new SqlBoolean(v < 0);
        SqlBoolean empty = default;
        int n = Bit(a.Value);
        n = n * 31 + Bit(SqlBoolean.Zero.Value);
        n = n * 31 + Bit(SqlBoolean.False.Value);
        n = n * 31 + Bit(SqlBoolean.True.Value);
        n = n * 31 + Bit(SqlBoolean.Null.IsNull);
        n = n * 31 + Bit(empty.Equals(SqlBoolean.Null));
        n = n * 31 + Bit(a.Equals(SqlBoolean.Zero));
        n = n * 31 + a.CompareTo(SqlBoolean.Zero);
        return n * 31 + empty.CompareTo(a);
    }

    public static int SqlBooleanParse(int v)
    {
        var parsed = SqlBoolean.Parse(v < 0 ? "False" : " -1");
        return Bit(parsed.Value) + Bit(SqlBoolean.Parse("Null").IsNull);
    }

    public static int SqlBooleanConvert(int v)
    {
        var value = v == 1 ? SqlBoolean.Null : new SqlBoolean(v < 0);
        int n = 0;
        var item1 = value.ToSqlByte();
        n = n * 31 + (item1.IsNull ? -1 : item1.Value);
        var item2 = value.ToSqlInt16();
        n = n * 31 + (item2.IsNull ? -1 : item2.Value);
        var item3 = value.ToSqlInt32();
        n = n * 31 + (item3.IsNull ? -1 : item3.Value);
        var item4 = value.ToSqlInt64();
        n = n * 31 + (item4.IsNull ? -1 : (int)item4.Value);
        var item5 = value.ToSqlSingle();
        n = n * 31 + (item5.IsNull ? -1 : Bits(item5.Value));
        var item6 = value.ToSqlDouble();
        n = n * 31 + (item6.IsNull ? -1 : Bits(item6.Value));
        return n;
    }

    public static int SqlByteState(int v)
    {
        SqlByte a = new SqlByte((byte)v);
        SqlByte empty = default;
        int n = a.Value;
        n = n * 31 + SqlByte.Zero.Value;
        n = n * 31 + SqlByte.MinValue.Value;
        n = n * 31 + SqlByte.MaxValue.Value;
        n = n * 31 + Bit(SqlByte.Null.IsNull);
        n = n * 31 + Bit(empty.Equals(SqlByte.Null));
        n = n * 31 + Bit(a.Equals(SqlByte.Zero));
        n = n * 31 + a.CompareTo(SqlByte.Zero);
        return n * 31 + empty.CompareTo(a);
    }

    public static int SqlByteParse(int v)
    {
        var parsed = SqlByte.Parse(v < 0 ? "12" : "255");
        return parsed.Value + Bit(SqlByte.Parse("Null").IsNull);
    }

    public static int SqlByteConvert(int v)
    {
        var value = v == 1 ? SqlByte.Null : new SqlByte((byte)(v & 63));
        int n = 0;
        var item0 = value.ToSqlBoolean();
        n = n * 31 + (item0.IsNull ? -1 : Bit(item0.Value));
        var item2 = value.ToSqlInt16();
        n = n * 31 + (item2.IsNull ? -1 : item2.Value);
        var item3 = value.ToSqlInt32();
        n = n * 31 + (item3.IsNull ? -1 : item3.Value);
        var item4 = value.ToSqlInt64();
        n = n * 31 + (item4.IsNull ? -1 : (int)item4.Value);
        var item5 = value.ToSqlSingle();
        n = n * 31 + (item5.IsNull ? -1 : Bits(item5.Value));
        var item6 = value.ToSqlDouble();
        n = n * 31 + (item6.IsNull ? -1 : Bits(item6.Value));
        return n;
    }

    public static int SqlInt16State(int v)
    {
        SqlInt16 a = new SqlInt16((short)v);
        SqlInt16 empty = default;
        int n = a.Value;
        n = n * 31 + SqlInt16.Zero.Value;
        n = n * 31 + SqlInt16.MinValue.Value;
        n = n * 31 + SqlInt16.MaxValue.Value;
        n = n * 31 + Bit(SqlInt16.Null.IsNull);
        n = n * 31 + Bit(empty.Equals(SqlInt16.Null));
        n = n * 31 + Bit(a.Equals(SqlInt16.Zero));
        n = n * 31 + a.CompareTo(SqlInt16.Zero);
        return n * 31 + empty.CompareTo(a);
    }

    public static int SqlInt16Parse(int v)
    {
        var parsed = SqlInt16.Parse(v < 0 ? "-32567" : "+224");
        return parsed.Value + Bit(SqlInt16.Parse("Null").IsNull);
    }

    public static int SqlInt16Convert(int v)
    {
        var value = v == 1 ? SqlInt16.Null : new SqlInt16((short)(v & 63));
        int n = 0;
        var item0 = value.ToSqlBoolean();
        n = n * 31 + (item0.IsNull ? -1 : Bit(item0.Value));
        var item1 = value.ToSqlByte();
        n = n * 31 + (item1.IsNull ? -1 : item1.Value);
        var item3 = value.ToSqlInt32();
        n = n * 31 + (item3.IsNull ? -1 : item3.Value);
        var item4 = value.ToSqlInt64();
        n = n * 31 + (item4.IsNull ? -1 : (int)item4.Value);
        var item5 = value.ToSqlSingle();
        n = n * 31 + (item5.IsNull ? -1 : Bits(item5.Value));
        var item6 = value.ToSqlDouble();
        n = n * 31 + (item6.IsNull ? -1 : Bits(item6.Value));
        return n;
    }

    public static int SqlInt32State(int v)
    {
        SqlInt32 a = new SqlInt32(v);
        SqlInt32 empty = default;
        int n = a.Value;
        n = n * 31 + SqlInt32.Zero.Value;
        n = n * 31 + SqlInt32.MinValue.Value;
        n = n * 31 + SqlInt32.MaxValue.Value;
        n = n * 31 + Bit(SqlInt32.Null.IsNull);
        n = n * 31 + Bit(empty.Equals(SqlInt32.Null));
        n = n * 31 + Bit(a.Equals(SqlInt32.Zero));
        n = n * 31 + a.CompareTo(SqlInt32.Zero);
        return n * 31 + empty.CompareTo(a);
    }

    public static int SqlInt32Parse(int v)
    {
        var parsed = SqlInt32.Parse(v < 0 ? "-2147483648" : "42");
        return parsed.Value + Bit(SqlInt32.Parse("Null").IsNull);
    }

    public static int SqlInt32Convert(int v)
    {
        var value = v == 1 ? SqlInt32.Null : new SqlInt32((int)(v & 63));
        int n = 0;
        var item0 = value.ToSqlBoolean();
        n = n * 31 + (item0.IsNull ? -1 : Bit(item0.Value));
        var item1 = value.ToSqlByte();
        n = n * 31 + (item1.IsNull ? -1 : item1.Value);
        var item2 = value.ToSqlInt16();
        n = n * 31 + (item2.IsNull ? -1 : item2.Value);
        var item4 = value.ToSqlInt64();
        n = n * 31 + (item4.IsNull ? -1 : (int)item4.Value);
        var item5 = value.ToSqlSingle();
        n = n * 31 + (item5.IsNull ? -1 : Bits(item5.Value));
        var item6 = value.ToSqlDouble();
        n = n * 31 + (item6.IsNull ? -1 : Bits(item6.Value));
        return n;
    }

    public static int SqlInt64State(int v)
    {
        SqlInt64 a = new SqlInt64((long)v * 7);
        SqlInt64 empty = default;
        int n = (int)a.Value;
        n = n * 31 + (int)SqlInt64.Zero.Value;
        n = n * 31 + (int)SqlInt64.MinValue.Value;
        n = n * 31 + (int)SqlInt64.MaxValue.Value;
        n = n * 31 + Bit(SqlInt64.Null.IsNull);
        n = n * 31 + Bit(empty.Equals(SqlInt64.Null));
        n = n * 31 + Bit(a.Equals(SqlInt64.Zero));
        n = n * 31 + a.CompareTo(SqlInt64.Zero);
        return n * 31 + empty.CompareTo(a);
    }

    public static int SqlInt64Parse(int v)
    {
        var parsed = SqlInt64.Parse(v < 0 ? "9223372036854775807" : "-37");
        return (int)parsed.Value + Bit(SqlInt64.Parse("Null").IsNull);
    }

    public static int SqlInt64Convert(int v)
    {
        var value = v == 1 ? SqlInt64.Null : new SqlInt64((long)(v & 63));
        int n = 0;
        var item0 = value.ToSqlBoolean();
        n = n * 31 + (item0.IsNull ? -1 : Bit(item0.Value));
        var item1 = value.ToSqlByte();
        n = n * 31 + (item1.IsNull ? -1 : item1.Value);
        var item2 = value.ToSqlInt16();
        n = n * 31 + (item2.IsNull ? -1 : item2.Value);
        var item3 = value.ToSqlInt32();
        n = n * 31 + (item3.IsNull ? -1 : item3.Value);
        var item5 = value.ToSqlSingle();
        n = n * 31 + (item5.IsNull ? -1 : Bits(item5.Value));
        var item6 = value.ToSqlDouble();
        n = n * 31 + (item6.IsNull ? -1 : Bits(item6.Value));
        return n;
    }

    public static int SqlSingleState(int v)
    {
        SqlSingle a = new SqlSingle(v / 3f);
        SqlSingle empty = default;
        int n = Bits(a.Value);
        n = n * 31 + Bits(SqlSingle.Zero.Value);
        n = n * 31 + Bits(SqlSingle.MinValue.Value);
        n = n * 31 + Bits(SqlSingle.MaxValue.Value);
        n = n * 31 + Bit(SqlSingle.Null.IsNull);
        n = n * 31 + Bit(empty.Equals(SqlSingle.Null));
        n = n * 31 + Bit(a.Equals(SqlSingle.Zero));
        n = n * 31 + a.CompareTo(SqlSingle.Zero);
        return n * 31 + empty.CompareTo(a);
    }

    public static int SqlSingleParse(int v)
    {
        var parsed = SqlSingle.Parse(v < 0 ? "-2.5e+3" : "1.75");
        return Bits(parsed.Value) + Bit(SqlSingle.Parse("Null").IsNull);
    }

    public static int SqlSingleConvert(int v)
    {
        var value = v == 1 ? SqlSingle.Null : new SqlSingle((float)(v & 63));
        int n = 0;
        var item0 = value.ToSqlBoolean();
        n = n * 31 + (item0.IsNull ? -1 : Bit(item0.Value));
        var item1 = value.ToSqlByte();
        n = n * 31 + (item1.IsNull ? -1 : item1.Value);
        var item2 = value.ToSqlInt16();
        n = n * 31 + (item2.IsNull ? -1 : item2.Value);
        var item3 = value.ToSqlInt32();
        n = n * 31 + (item3.IsNull ? -1 : item3.Value);
        var item4 = value.ToSqlInt64();
        n = n * 31 + (item4.IsNull ? -1 : (int)item4.Value);
        var item6 = value.ToSqlDouble();
        n = n * 31 + (item6.IsNull ? -1 : Bits(item6.Value));
        return n;
    }

    public static int SqlDoubleState(int v)
    {
        SqlDouble a = new SqlDouble(v / 3d);
        SqlDouble empty = default;
        int n = Bits(a.Value);
        n = n * 31 + Bits(SqlDouble.Zero.Value);
        n = n * 31 + Bits(SqlDouble.MinValue.Value);
        n = n * 31 + Bits(SqlDouble.MaxValue.Value);
        n = n * 31 + Bit(SqlDouble.Null.IsNull);
        n = n * 31 + Bit(empty.Equals(SqlDouble.Null));
        n = n * 31 + Bit(a.Equals(SqlDouble.Zero));
        n = n * 31 + a.CompareTo(SqlDouble.Zero);
        return n * 31 + empty.CompareTo(a);
    }

    public static int SqlDoubleParse(int v)
    {
        var parsed = SqlDouble.Parse(v < 0 ? "1.25" : "1,000.5");
        return Bits(parsed.Value) + Bit(SqlDouble.Parse("Null").IsNull);
    }

    public static int SqlDoubleConvert(int v)
    {
        var value = v == 1 ? SqlDouble.Null : new SqlDouble((double)(v & 63));
        int n = 0;
        var item0 = value.ToSqlBoolean();
        n = n * 31 + (item0.IsNull ? -1 : Bit(item0.Value));
        var item1 = value.ToSqlByte();
        n = n * 31 + (item1.IsNull ? -1 : item1.Value);
        var item2 = value.ToSqlInt16();
        n = n * 31 + (item2.IsNull ? -1 : item2.Value);
        var item3 = value.ToSqlInt32();
        n = n * 31 + (item3.IsNull ? -1 : item3.Value);
        var item4 = value.ToSqlInt64();
        n = n * 31 + (item4.IsNull ? -1 : (int)item4.Value);
        var item5 = value.ToSqlSingle();
        n = n * 31 + (item5.IsNull ? -1 : Bits(item5.Value));
        return n;
    }
}
