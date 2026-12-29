#nullable disable
using System;
using System.Globalization;
using System.ComponentModel;
using P = System.ComponentModel.MaskedTextProvider;
using H = System.ComponentModel.MaskedTextResultHint;

public static class Containers32Cases
{
    private static int Hash(string s)
    {
        int n = 17;
        for (int i = 0; i < s.Length; i++) n = unchecked(n * 31 + s[i]);
        return n;
    }

    private static int Result(bool b, int at, H hint)
    {
        return (b ? 1 : 0) + 3 * at + 107 * (int)hint;
    }

    public static int Defaults(int x)
    {
        var p = new P(x < 0 ? "00/LL" : "0#-aa");
        return Hash(p.Mask) + p.Length * 31 + p.PromptChar + p.PasswordChar + P.DefaultPasswordChar
            + P.InvalidIndex + p.LastAssignedPosition + (p.SkipLiterals ? 2 : 0) + (p.ResetOnSpace ? 4 : 0)
            + (p.ResetOnPrompt ? 8 : 0) + (p.IncludePrompt ? 16 : 0) + (p.IncludeLiterals ? 32 : 0)
            + (p.AllowPromptAsInput ? 64 : 0) + (p.AsciiOnly ? 128 : 0) + (p.IsPassword ? 256 : 0);
    }

    public static int Tokens(int x)
    {
        var p = new P(@"\0>LL\#0a#9?<|C&$./,:", CultureInfo.InvariantCulture);
        return Hash(p.ToDisplayString()) + Hash(p.ToString()) + p.EditPositionCount + p.AvailableEditPositionCount
            + (p.Culture == null ? 3 : 0) + p[1 + (x & 7)];
    }

    public static int Casing(int x)
    {
        var p = new P(">LL-<LL|AA", false);
        bool ok = p.Set(x < 0 ? "hQFo34" : "aB-XYñ0");
        return (ok ? 1 : 0) + Hash(p.ToDisplayString()) + (p.MaskCompleted ? 5 : 0) + (p.MaskFull ? 8 : 0);
    }

    public static int Password(int x)
    {
        var p = new P("(00)-99", '*', false);
        p.Add(x < 0 ? "123" : "42");
        return Hash(p.ToDisplayString()) + 3 * Hash(p.ToString(false)) + 5 * Hash(p.ToString(true))
            + 7 * Hash(p.ToString(false, false)) + 11 * Hash(p.ToString(true, false)) + p[1];
    }

    public static int Slices(int x)
    {
        var p = new P("00-00", CultureInfo.InvariantCulture, '@', false);
        p.Set("123");
        int n = x & 3;
        return Hash(p.ToString(n, 4)) + Hash(p.ToString(false, n, 3)) + Hash(p.ToString(true, true, n, 4))
            + Hash(p.ToString(false, true, true, n, 4)) + Hash(p.ToString(-3, n));
    }

    public static int Flags(int x)
    {
        var p = new P("00-99", CultureInfo.InvariantCulture, true);
        p.IncludePrompt = x < 0;
        p.IncludeLiterals = x > 0;
        p.ResetOnPrompt = false;
        p.ResetOnSpace = false;
        p.SkipLiterals = false;
        p.PromptChar = '?';
        p.PasswordChar = '%';
        p.Set("123");
        int n = Hash(p.ToString()) + Hash(p.ToDisplayString());
        p.IsPassword = false;
        p.IsPassword = true;
        return n + Hash(p.ToDisplayString()) + p.PasswordChar + p.PromptChar;
    }

    public static int Availability(int x)
    {
        var p = new P("00-99");
        p.Set(x < 0 ? "12" : x > 0 ? "1234" : "8");
        return p.AssignedEditPositionCount + p.AvailableEditPositionCount * 5 + p.EditPositionCount * 25
            + (p.MaskCompleted ? 128 : 0) + (p.MaskFull ? 256 : 0) + p.LastAssignedPosition * 512
            + (p.IsEditPosition(x) ? 17 : 0) + (p.IsAvailablePosition(x) ? 31 : 0);
    }

    public static int Search(int x)
    {
        var p = new P("(00) 0-00");
        p.Set("1_2");
        bool f = x < 0;
        return p.FindEditPositionFrom(3, f) + p.FindNonEditPositionFrom(5, f) * 10
            + p.FindUnassignedEditPositionFrom(4, f) * 100 + p.FindAssignedEditPositionFrom(4, f) * 1000
            + p.FindEditPositionInRange(-1, 6, f) * 10000 + p.FindNonEditPositionInRange(1, 8, f) * 100000
            + p.FindAssignedEditPositionInRange(1, 9, f) * 1000000
            + p.FindUnassignedEditPositionInRange(3, 6, f) * 10000000;
    }

    public static int Positions(int x)
    {
        var p = new P(x < 0 ? "(00) 0-00" : "00/00");
        var it = p.EditPositions;
        int n = 0;
        while (it.MoveNext()) n = n * 10 + (int)it.Current;
        return n;
    }

    public static int StaticChecks(int x)
    {
        char c = x < 0 ? '\n' : x > 0 ? '汉' : '\0';
        return (P.IsValidInputChar(c) ? 1 : 0) + (P.IsValidMaskChar(c) ? 2 : 0)
            + (P.IsValidPasswordChar(c) ? 4 : 0) + (P.GetOperationResultFromHint((H)x) ? 8 : 0);
    }

    public static int CheckChar(int x)
    {
        var p = new P("L0-a#?", CultureInfo.InvariantCulture, false, '_', '\0', x < 0);
        p.ResetOnPrompt = false;
        var c = x < 0 ? '汉' : x > 0 ? '_' : '2';
        int v = 0;
        for (int i = -1; i <= p.Length; ++i)
        {
            bool ok = p.VerifyChar(c, i, out H hint);
            v = v * 31 + Result(ok, i, hint);
        }
        return v;
    }

    public static int Escape(int x)
    {
        var p = new P("00-00");
        p.SkipLiterals = x >= 0;
        p.ResetOnPrompt = x <= 0;
        return (p.VerifyEscapeChar('-', 2) ? 1 : 0) + (p.VerifyEscapeChar('_', 1) ? 2 : 0)
            + (p.VerifyEscapeChar(' ', 1) ? 4 : 0) + (p.VerifyEscapeChar(' ', -1) ? 8 : 0)
            + (p.VerifyString("12-34") ? 16 : 0);
    }

    public static int Validate(int x)
    {
        var p = new P("00-LL");
        p.Set("15AB");
        bool ok = p.VerifyString(x < 0 ? "12A4" : x > 0 ? "15-AB" : null, out int pos, out var hint);
        return Hash(p.ToDisplayString()) + Result(ok, pos, hint);
    }

    public static int Append(int x)
    {
        var p = new P("00-00");
        p.Add('1');
        bool ok = p.Add(x < 0 ? 'q' : '2', out int pos, out var hint);
        int n = Result(ok, pos, hint);
        ok = p.Add(x < 0 ? "23" : "-34", out pos, out hint);
        return n * 31 + Result(ok, pos, hint) + Hash(p.ToDisplayString());
    }

    public static int SetRollback(int x)
    {
        var p = new P("00-AA");
        p.Set("12-A7");
        bool ok = p.Set(x < 0 ? "1" : x > 0 ? "31A!" : "12345", out int pos, out var hint);
        return Hash(p.ToString(true, true)) + Result(ok, pos, hint);
    }

    public static int Insert(int x)
    {
        var p = new P("00-00");
        p.InsertAt("12", 0);
        p.InsertAt('3', 1);
        bool ok = p.InsertAt('7', x & 3, out int pos, out var hint);
        int n = Result(ok, pos, hint) + Hash(p.ToDisplayString());
        ok = p.InsertAt("82", 0, out pos, out hint);
        return n + Result(ok, pos, hint) + Hash(p.ToDisplayString());
    }

    public static int Replace(int x)
    {
        var p = new P("00-00");
        p.Set("1234");
        p.Replace('8', 0);
        p.Replace("55", 1);
        bool ok = p.Replace(x < 0 ? '_' : '9', 2, out int pos, out var hint);
        int n = Result(ok, pos, hint) + Hash(p.ToDisplayString());
        ok = p.Replace(x > 0 ? "7" : "a", 1, out pos, out hint);
        return n * 31 + Result(ok, pos, hint) + Hash(p.ToDisplayString());
    }

    public static int ReplaceRange(int x)
    {
        var p = new P("00-00");
        p.Set("1234");
        bool ok = p.Replace(x < 0 ? '7' : '9', 0, 1, out int pos, out var hint);
        int n = Result(ok, pos, hint) + Hash(p.ToDisplayString());
        ok = p.Replace(x > 0 ? "78" : "4", 1, 3, out pos, out hint);
        return n * 31 + Result(ok, pos, hint) + Hash(p.ToDisplayString());
    }

    public static int Delete(int x)
    {
        var p = new P("00-0000");
        p.Set("123456");
        p.RemoveAt(2);
        p.RemoveAt(1, 2);
        bool ok = p.RemoveAt(x & 3, 4, out int pos, out var hint);
        return Result(ok, pos, hint) + Hash(p.ToDisplayString());
    }

    public static int Clear(int x)
    {
        var p = new P("00-00");
        p.Set(x < 0 ? "12" : x > 0 ? "1234" : "");
        p.Remove();
        bool ok = p.Remove(out int pos, out var hint);
        int n = Result(ok, pos, hint) + Hash(p.ToDisplayString());
        p.Clear(out hint);
        p.Clear();
        return n + (int)hint + Hash(p.ToDisplayString());
    }

    public static int Clone(int x)
    {
        var p = new P("00-00");
        p.Set("12");
        var q = (P)p.Clone();
        q.Add(x < 0 ? '3' : '4');
        p.PromptChar = '?';
        return Hash(p.ToDisplayString()) + Hash(q.ToDisplayString());
    }

    public static int Errors(int x)
    {
        int n = 0;
        try { _ = new P(null); } catch (ArgumentNullException) { n = 1; }
        try { _ = new P(""); } catch (ArgumentException) { n += 2; }
        try { _ = new P("\t"); } catch (ArgumentException) { n += 4; }
        var p = new P("00");
        try { _ = p[x]; } catch (IndexOutOfRangeException) { n += 8; }
        try { p.PasswordChar = '_'; } catch (InvalidOperationException) { n += 16; }
        try { p.Set(null); } catch (ArgumentNullException) { n += 32; }
        return n;
    }

public static int ExpandRange(int x)
    {
        var p = new P("00-00");
        p.Set(x == 0 ? "" : x < 0 ? "1" : "123");
        bool ok = p.Replace("23", 1, 2, out int at, out var hint);
        return Result(ok, at, hint) + Hash(p.ToDisplayString());
    }

    public static int ShiftRollback(int x)
    {
        var p = new P("00LL");
        p.Set("12AB");
        bool ok = p.InsertAt('7', 0, out int at, out var hint);
        int n = Result(ok, at, hint) + Hash(p.ToDisplayString());
        ok = p.RemoveAt(0, x & 1, out at, out hint);
        return n * 31 + Result(ok, at, hint) + Hash(p.ToDisplayString());
    }

    public static int ReverseRange(int x)
    {
        var p = new P("00-00");
        p.Set("1234");
        bool ok = p.RemoveAt(2, x < 0 ? -1 : 0, out int at, out var hint);
        int n = Result(ok, at, hint);
        ok = p.Replace("", 1, 10, out at, out hint);
        return Hash(p.ToDisplayString()) + 31 * n + Result(ok, at, hint);
    }

    public static int EscapedLiterals(int x)
    {
        var p = new P(@"\0\\\-00\L");
        bool ok = p.Set(x < 0 ? @"0\-12L" : "42", out int at, out var hint);
        return Hash(p.ToDisplayString()) + Result(ok, at, hint) + p.EditPositionCount;
    }

    public static int LiteralAppend(int x)
    {
        var a = new P("00-00");
        a.Set("12");
        bool ok = a.Add('-', out int at, out var hint);
        int n = Result(ok, at, hint);
        ok = a.Add(x < 0 ? "-" : "-4", out at, out hint);
        return 31 * n + Result(ok, at, hint) + Hash(a.ToDisplayString());
    }

    public static int OptionalSlots(int x)
    {
        var p = new P("9#-?aC");
        p.ResetOnSpace = false;
        var ok = p.Set(x < 0 ? " + A " : "1-az3", out int at, out var hint);
        return Hash(p.ToDisplayString()) + Result(ok, at, hint) + (p.MaskCompleted ? 7 : 0)
            + (p.MaskFull ? 13 : 0);
    }

    public static int InputRestrictions(int x)
    {
        var p = new P("A&", CultureInfo.InvariantCulture, false, '_', '\0', true);
        p.ResetOnPrompt = false;
        bool ok = p.VerifyChar(x < 0 ? 'é' : '١', 0, out var hint);
        int n = Result(ok, 0, hint);
        ok = p.VerifyChar(x < 0 ? '_' : '€', 1, out hint);
        return n * 31 + Result(ok, 1, hint);
    }
}
