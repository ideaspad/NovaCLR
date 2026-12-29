#nullable disable
using System;
using Interaction = Microsoft.VisualBasic.Interaction;
using S = Microsoft.VisualBasic.Strings;
using M = Microsoft.VisualBasic.CompareMethod;
using Microsoft.VisualBasic.CompilerServices;
using V = Microsoft.VisualBasic.Conversion;
using I = Microsoft.VisualBasic.Information;
using C = Microsoft.VisualBasic.CompilerServices.Conversions;
using O = Microsoft.VisualBasic.CompilerServices.Operators;
using T = Microsoft.VisualBasic.CompilerServices.ObjectType;

public static class Component32Cases
{
    private static int Hash(string value)
    {
        if (value == null) return -1;
        int hash = 17;
        for (int i = 0; i < value.Length; i++) hash = unchecked(hash * 31 + value[i]);
        return hash;
    }

    private static string Numeric(int x)
    {
        if (x == 0) return "2.5";
        if (x == 1) return "3.5";
        if (x == -1) return " &H71";
        return x < 0 ? "&O67" : "1.25e2";
    }

    public static int NarrowText(int x)
    {
        string s = Numeric(x);
        return C.ToSByte(s) + C.ToByte(s) * 3 + C.ToShort(s) * 5 + C.ToUShort(s) * 7
            + C.ToInteger(s) * 11 + (int)C.ToUInteger(s) * 13 + (int)C.ToLong(s) * 17
            + (int)C.ToULong(s) * 19 + (C.ToBoolean(s) ? 23 : 29);
    }

    public static int LegacyText(int x)
    {
        string s = Numeric(x);
        return ByteType.FromString(s) + ShortType.FromString(s) * 3 + IntegerType.FromString(s) * 5
            + (int)LongType.FromString(s) * 7 + (BooleanType.FromString(s) ? x : 0);
    }

    public static int BooleanBoxes(int x)
    {
        object a = x != 0;
        return C.ToByte(a) + (C.ToSByte(a) << 8) + C.ToShort(a) + C.ToUShort(a)
            + C.ToInteger(a) + (int)C.ToUInteger(a) + (int)C.ToLong(a) + (int)C.ToULong(a)
            + (int)C.ToSingle(a) + (int)C.ToDouble(a) + (C.ToBoolean(a) ? 11 : 7)
            + (int)C.ToDecimal(a) + (int)C.ToDecimal(x != 0) + (int)DecimalType.FromBoolean(x != 0);
    }

    public static int LegacyBoxes(int x)
    {
        object a = x & 127;
        return ByteType.FromObject(a) + ShortType.FromObject(a) * 3 + IntegerType.FromObject(a) * 5
            + (int)LongType.FromObject(a) * 7 + (BooleanType.FromObject(a) ? x : 0)
            + Hash(StringType.FromObject(a)) + Hash(C.ToString(a));
    }

    public static int DecimalText(int x)
    {
        string s = x > 0 ? "(2,700.5)" : "0.0010";
        object input = s;
        return (int)C.ToDecimal(s) + (int)C.ToDecimal(input)
            + (int)DecimalType.FromString(s) + (int)DecimalType.FromString(s, null)
            + (int)DecimalType.FromObject(input) + (int)DecimalType.FromObject(input, null)
            + (int)DecimalType.Parse(s, null);
    }

    public static int DecimalDisplay(int x)
    {
        decimal n = x > 0 ? -8.500m : 5.125m;
        return Hash(C.ToString(n)) + Hash(C.ToString(n, null)) * 3
            + Hash(StringType.FromDecimal(n)) * 5 + Hash(StringType.FromDecimal(n, null)) * 7;
    }

    public static int BinaryText(int x)
    {
        string s = x > 0 ? "(1,234.5)" : "2.05E2";
        object boxed = s;
        return (int)(C.ToSingle(s) + C.ToDouble(s) + SingleType.FromString(s)
            + DoubleType.FromString(s) + DoubleType.Parse(s) + DoubleType.Parse(s, null)
            + SingleType.FromString(s, null) + DoubleType.FromString(s, null)
            + SingleType.FromObject(boxed) + DoubleType.FromObject(boxed)
            + SingleType.FromObject(boxed, null) + DoubleType.FromObject(boxed, null));
    }

    public static int BinaryDisplay(int x)
    {
        float f = x < 0 ? -0.125f : 12345.25f;
        double d = x < 0 ? 1.0625 : -0.875;
        return Hash(C.ToString(f)) + Hash(C.ToString(f, null)) + Hash(StringType.FromSingle(f)) * 3
            + Hash(StringType.FromSingle(f, null)) + Hash(C.ToString(d)) + Hash(C.ToString(d, null))
            + Hash(StringType.FromDouble(d)) * 5 + Hash(StringType.FromDouble(d, null));
    }

    public static int Characters(int x)
    {
        string s = x < 0 ? "A\u0000B" : "\ud83d\ude03!";
        object boxed = s;
        var a = C.ToCharArrayRankOne(s);
        var b = C.ToCharArrayRankOne(boxed);
        var c = CharArrayType.FromString(s);
        var d = CharArrayType.FromObject(boxed);
        a[1] = 'z';
        return Hash(C.FromCharArray(a)) + Hash(C.FromCharArraySubset(b, 1, 2)) * 5
            + c[1] * 3 + d[2] + C.ToChar(boxed) + CharType.FromObject(boxed);
    }

    public static int NullInputs(int x)
    {
        return C.ToInteger((string)null) + C.ToInteger((object)null)
            + Hash(C.ToString((object)null)) + C.ToCharArrayRankOne((string)null).Length
            + Hash(C.FromCharArray(null)) + C.ToChar((object)null)
            + (C.ToBoolean((object)null) ? 1 : x);
    }

    public static int BadBoolean(int x)
    {
        string s = x < 0 ? "not true" : x > 0 ? "False" : null;
        try { return BooleanType.FromString(s) ? 10 : 20; }
        catch (InvalidCastException) { return x ^ 73; }
    }

    public static int InvalidNumbers(int x)
    {
        try
        {
            if (x == 0) return C.ToInteger("wrong");
            if (x == 1) return C.ToByte(-1);
            if (x == -1) return C.ToChar((object)65);
            if (x < 0) return (int)C.ToLong("9223372036854775808");
            return (int)DoubleType.Parse("&H23");
        }
        catch (InvalidCastException) { return x ^ 37; }
        catch (OverflowException) { return x ^ 11; }
        catch (FormatException) { return x ^ 19; }
    }

    public static int WideIntegers(int x)
    {
        long i = C.ToLong("9223372036854775807");
        ulong u = C.ToULong("18446744073709551615");
        long h = C.ToLong("&HFFFFFFFFFFFFFFFF");
        return (int)(i >> 32) + (int)(u >> 32) + (int)h + C.ToInteger("-3.5") + x;
    }

    public static int Information(int x)
    {
        object value = x;
        return Hash(I.TypeName(value)) + Hash(Versioned.TypeName(value)) + (int)I.VarType(value) * 3
            + (I.IsReference(value) ? 1 : 2) + (I.IsArray(value) ? 4 : 8)
            + (I.IsNothing(value) ? 16 : 32) + (I.IsDBNull(value) ? 64 : 128)
            + (I.IsError(value) ? 256 : 512) + I.QBColor(x & 15);
    }

    public static int NumericDetection(int x)
    {
        string s = x == 0 ? null : x > 0 ? "&HAB" : "test";
        return (I.IsNumeric(s) ? 1 : 0) + (Versioned.IsNumeric(s) ? 2 : 0)
            + (I.IsNumeric(x) ? 4 : 0) + (I.IsReference(s) ? 8 : 0)
            + (I.IsNothing(s) ? 16 : 0) + Hash(I.TypeName(s));
    }

    public static int TypeAliases(int x)
    {
        string input = x < 0 ? "System.Int32" : x > 0 ? "UInt32" : null;
        string alias = x < 0 ? "Integer" : "UInteger";
        return Hash(I.VbTypeName(input)) + Hash(I.SystemTypeName(alias))
            + Hash(Versioned.VbTypeName(input)) * 3 + Hash(Versioned.SystemTypeName(alias)) * 5;
    }

    public static int Notation(int x)
    {
        object n = x;
        object real = x < 0 ? -4.25 : 2.75;
        return Hash(V.Hex(n)) + Hash(V.Oct(n)) * 3 + Hash(V.Str(real)) * 7
            + (int)(double)V.Int(real) * 11 + (int)(double)V.Fix(real) * 13;
    }

    public static int CompareText(int x)
    {
        string first = x < 0 ? "abc" : x > 0 ? "aa" : null;
        return O.CompareString(first, "ABC", false) + O.CompareString(first, "ABC", true) * 3
            + StringType.StrCmp(first, "ABC", false) * 5 + StringType.StrCmp(first, "ABC", true) * 7;
    }

    public static int SignedArithmetic(int x)
    {
        object a = x % 113;
        object b = -3;
        return (int)O.AddObject(a, b) + (int)O.SubtractObject(a, b) * 3 + (int)O.MultiplyObject(a, b) * 5
            + (int)O.IntDivideObject(a, b) * 7 + (int)O.ModObject(a, b) * 11 + (int)(double)O.DivideObject(a, b)
            + (int)(double)O.ExponentObject(a, 2);
    }

    public static int LegacyArithmetic(int x)
    {
        object a = x % 113;
        object b = -3;
        return (int)T.AddObj(a, b) + (int)T.SubObj(a, b) * 3 + (int)T.MulObj(a, b) * 5
            + (int)T.IDivObj(a, b) * 7 + (int)T.ModObj(a, b) * 11 + (int)(double)T.DivObj(a, b)
            + (int)(double)T.PowObj(a, 2);
    }

    public static int Mask(int x)
    {
        object a = x;
        object b = 51;
        return (int)O.AndObject(a, b) + (int)O.OrObject(a, b) * 3 + (int)O.XorObject(a, b) * 5
            + (int)O.NotObject(a) + (int)O.LeftShiftObject(a, 5) + (int)O.RightShiftObject(a, 3);
    }

    public static int LegacyMask(int x)
    {
        object a = x;
        object b = 51;
        return (int)T.BitAndObj(a, b) + (int)T.BitOrObj(a, b) * 3 + (int)T.BitXorObj(a, b) * 5
            + (int)T.NotObj(a) + (int)T.ShiftLeftObj(a, 5) + (int)T.ShiftRightObj(a, 3)
            + ((bool)T.XorObj(a, b) ? 9 : 13);
    }

    public static int Unary(int x)
    {
        object a = x % 19;
        object b = T.GetObjectValuePrimitive(a);
        GC.Collect();
        return (int)O.PlusObject(a) + (int)O.NegateObject(b) * 3
            + (int)T.PlusObj(a) * 5 + (int)T.NegObj(b) * 7 + (a == b ? 11 : 17);
    }

    public static int Widening(int x)
    {
        object max = int.MaxValue;
        object min = int.MinValue;
        long a = (long)O.AddObject(max, 1);
        long b = (long)O.SubtractObject(min, 1);
        long c = (long)O.MultiplyObject(max, 2);
        long d = (long)O.NegateObject(min);
        long e = (long)O.IntDivideObject(min, -1);
        return (int)(a >> 16) + (int)(b >> 16) + (int)(c >> 16) + (int)(d + e) + x;
    }

    public static int Relation(int x)
    {
        object a = x;
        object b = 0;
        return ((bool)O.CompareObjectEqual(a, b, false) ? 1 : 0)
            | ((bool)O.CompareObjectNotEqual(a, b, false) ? 2 : 0)
            | ((bool)O.CompareObjectGreater(a, b, false) ? 4 : 0)
            | ((bool)O.CompareObjectGreaterEqual(a, b, false) ? 8 : 0)
            | ((bool)O.CompareObjectLess(a, b, false) ? 16 : 0)
            | ((bool)O.CompareObjectLessEqual(a, b, false) ? 32 : 0);
    }

    public static int ConditionalRelation(int x)
    {
        object a = x;
        object b = 0;
        return (O.ConditionalCompareObjectEqual(a, b, false) ? 1 : 0)
            | (O.ConditionalCompareObjectNotEqual(a, b, false) ? 2 : 0)
            | (O.ConditionalCompareObjectGreater(a, b, false) ? 4 : 0)
            | (O.ConditionalCompareObjectGreaterEqual(a, b, false) ? 8 : 0)
            | (O.ConditionalCompareObjectLess(a, b, false) ? 16 : 0)
            | (O.ConditionalCompareObjectLessEqual(a, b, false) ? 32 : 0);
    }

    public static int TextOperators(int x)
    {
        object prefix = x < 0 ? "v" : null;
        object n = x;
        return Hash((string)O.ConcatenateObject(prefix, n)) + Hash((string)T.StrCatObj(n, prefix)) * 3
            + T.ObjTst(n, 0, false) + (O.ConditionalCompareObjectEqual("x", "X", true) ? 11 : 17);
    }

    public static int ArithmeticErrors(int x)
    {
        try
        {
            if (x > 0) return (int)O.IntDivideObject(x, 0);
            if (x == 0) return (int)T.IDivObj(int.MinValue, -1);
            return (int)O.ModObject(x, 0);
        }
        catch (DivideByZeroException) { return x ^ 7; }
        catch (OverflowException) { return x ^ 13; }
    }

    public static int CharacterCase(int x)
    {
        string s = x < 0 ? null : x > 0 ? "Az" : "";
        var c = S.Chr(65 + (x & 15));
        return S.Asc(c) + S.Asc("abcd") + S.LCase(c) * 5 + S.UCase('d') * 7
            + Hash(S.UCase(s)) + Hash(S.LCase(s)) * 3;
    }

    public static int ReverseText(int x)
    {
        string text = x < 0 ? "A\ud83d\ude00b" : x > 0 ? "ab\u0301!" : null;
        return Hash(S.StrReverse(text)) + Hash((string)S.StrDup(4, (object)"test")) + x;
    }

    public static int CharacterErrors(int x)
    {
        try
        {
            if (x == 0) return S.Asc("");
            if (x == -1) return S.Asc('\u00e9');
            return S.Chr(x);
        }
        catch (ArgumentException) { return x ^ 3; }
        catch (NotSupportedException) { return x ^ 5; }
    }

    public static int Sizes(int x)
    {
        return S.Len((object)x) + S.Len((object)"xyz") + S.Len((object)null)
            + S.Len(4m) * 3 + S.Len(new DateTime(123)) * 5 + x;
    }

    public static int Find(int x)
    {
        string s = x < 0 ? "AbAbA" : x == 0 ? "" : "cabAba";
        return S.InStr(s, "ab", M.Binary) + S.InStr(2, s, "ba", M.Text) * 3
            + S.InStrRev(s, "ab", -1, M.Text) * 5 + S.InStrRev(s, "ab", 3, M.Binary) * 7
            + S.StrComp(s, "ABC", M.Text) * 11 + S.InStr(1, s, "", M.Binary) * 13;
    }

    public static int SplitAndJoin(int x)
    {
        var input = x < 0 ? "a0A1a" : x > 0 ? "ababa" : null;
        var parts = S.Split(input, "a", x < 0 ? -1 : 2, M.Text);
        return parts.Length + Hash(S.Join(parts, "|")) * 3
            + Hash(S.Replace(input, "a", "xy", 2, x < 0 ? 1 : -1, M.Text)) * 7;
    }

    public static int FilterStrings(int x)
    {
        var input = new string[] { "first", "SECOND", null, "", "last" };
        var output = S.Filter(input, "s", x < 0, M.Text);
        return Hash(S.Join(output, ":")) + output.Length + x;
    }

    public static int FilterObjects(int x)
    {
        var input = new object[] { "first", x, true, "last" };
        var output = S.Filter(input, "s", x < 0, M.Binary);
        return Hash(S.Join(output, ":")) + Hash(S.Join(input, "|")) * 5 + output.Length;
    }

    public static int SelectCase(int x)
    {
        object a = Interaction.IIf(x < 0, x, 5);
        object b = Interaction.Choose(x == 0 ? 1.5 : 2.1, x, 9);
        object c = Interaction.Switch(x < 0, 71, true, x);
        return (int)a + (int)b * 3 + (int)c * 5;
    }

    public static int Partition(int x)
    {
        return Hash(Interaction.Partition(x, 0, 9, 3))
            + Hash(Interaction.Partition(x, 2, 7, 1)) * 7
            + Hash(Interaction.Partition(x, 3, 100, 37)) * 11;
    }

    public static int StringBounds(int x)
    {
        try
        {
            if (x == 0) return S.InStr(0, "abc", "a", M.Binary);
            if (x == 1) return S.InStrRev("abc", "b", -2, M.Text);
            if (x < 0) return S.Split("ababa", "b", 0, M.Binary).Length;
            return Hash(S.Replace("a", "a", "b", 1, -2, M.Text));
        }
        catch (ArgumentException) { return x ^ 17; }
        catch (IndexOutOfRangeException) { return x ^ 19; }
    }

    public static int BooleanOperators(int x)
    {
        object a = x < 0;
        object b = x == 0;
        return ((bool)O.AndObject(a, b) ? 1 : 0) + ((bool)O.OrObject(a, b) ? 2 : 0)
            + ((bool)O.NotObject(a) ? 4 : 0) + ((bool)O.XorObject(a, "True") ? 8 : 0)
            + (short)O.NegateObject(a) * 17 + (short)O.AddObject(a, b) * 23;
    }

    public static int FloatingOperators(int x)
    {
        object a = x < 0 ? -0.5 : 4.5;
        object b = 2;
        return (int)(double)O.AddObject(a, b) + (int)(double)O.DivideObject(a, b)
            + (int)(double)O.ModObject(a, b) + (int)(long)O.NotObject(a)
            + (int)(long)O.IntDivideObject(a, b);
    }

    public static int LegacyCompare(int x)
    {
        string a = x < 0 ? "z" : x > 0 ? "ABCXY" : "";
        return T.ObjTst(a, "ABC", false) + StringType.StrCmp(a, "ABC", false) * 3;
    }

    public static int NullArithmetic(int x)
    {
        object missing = null;
        object n = x;
        return (int)O.AddObject(missing, n) + (int)O.PlusObject(missing)
            + (int)O.NotObject(missing) + (O.ConditionalCompareObjectEqual(missing, n, false) ? 3 : 5);
    }

    public static int MoreConversions(int x)
    {
        object flag = x != 0;
        object value = x < 0 ? "3.5" : "-2.75";
        return C.ToInteger(value) + Hash(C.ToString(flag)) + Hash(V.Str(flag))
            + Hash(V.Hex(value)) + Hash(V.Oct(value)) + Hash(V.Str(value));
    }

    public static int ArrayInformation(int x)
    {
        int[] numbers = new int[x & 3];
        return (I.IsArray(numbers) ? 1 : 0) + (I.IsReference(numbers) ? 2 : 0)
            + (I.IsNumeric(numbers) ? 4 : 0) + (int)I.VarType(numbers)
            + Hash(I.TypeName(numbers)) + Hash(Versioned.TypeName(numbers));
    }

    public static int ErrorInformation(int x)
    {
        Exception ex = new ArgumentException("argument");
        return I.IsError(ex) ? x : -1;
    }
}
