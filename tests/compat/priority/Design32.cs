using System;
using System.Globalization;
using M = System.ComponentModel.MaskedTextProvider;
using Hint = System.ComponentModel.MaskedTextResultHint;

public static class Design32Cases
{
    private static int Text(string s)
    {
        int h = 17;
        for (int i = 0; i < s.Length; ++i) h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static int Result(bool ok, int p, int h) => (ok ? 10000 : 0) + p * 100 + h;

    public static int MaskLayout(int x)
    {
        var m = new M(x < 0 ? @"\0#$:|L\,\&" : "0.0,9/0:$0");
        int h = m.Length * 1000 + m.EditPositionCount * 10 + m[x & 1];
        return unchecked(h * 31 + Text(m.Mask) * 7 + Text(m.ToDisplayString()));
    }

    public static int MaskConstructorOptions(int x)
    {
        var a = new M("00", x < 0);
        var b = new M("0L", CultureInfo.InvariantCulture);
        var c = new M("9#", b.Culture, x > 0);
        var d = new M("C", '~', x == 0);
        var e = new M("&L", CultureInfo.InvariantCulture, '+', x != 0);
        int flags = (a.AsciiOnly ? 1 : 0) + (b.AsciiOnly ? 2 : 0) + (c.AsciiOnly ? 4 : 0) +
            (d.AllowPromptAsInput ? 8 : 0) + (e.AllowPromptAsInput ? 16 : 0);
        return flags * 10000 + d.PasswordChar * 100 + e.PasswordChar;
    }

    public static int MaskState(int x)
    {
        var m = new M("00-99", CultureInfo.InvariantCulture, true, '?', '!', false);
        bool ok = m.Set(x == 0 ? "1" : x < 0 ? "12-3" : "1234");
        int h = (ok ? 1 : 0) + (m.MaskCompleted ? 2 : 0) + (m.MaskFull ? 4 : 0);
        h = h * 10 + m.LastAssignedPosition;
        h = h * 10 + m.AssignedEditPositionCount;
        h = h * 10 + m.AvailableEditPositionCount;
        return h * 1000 + m.PromptChar + m[3];
    }

    public static int MaskFormat(int x)
    {
        var m = new M("00-99");
        m.Set("1_-2");
        m.PromptChar = '~';
        m.PasswordChar = '!';
        m.IncludeLiterals = x >= 0;
        m.IncludePrompt = x <= 0;
        int h = Text(m.ToString());
        h = unchecked(h * 31 + Text(m.ToString(false)));
        h = unchecked(h * 31 + Text(m.ToString(!m.IncludePrompt, !m.IncludeLiterals)));
        h = unchecked(h * 31 + Text(m.ToString(x, 3)));
        h = unchecked(h * 31 + Text(m.ToString(false, 1, 3)));
        h = unchecked(h * 31 + Text(m.ToString(true, false, 1, 12)));
        return unchecked(h * 31 + Text(m.ToString(false, true, true, 0, 5)));
    }

    public static int MaskCasing(int x)
    {
        var m = new M(@">L?-\L<a&|C");
        var ok = m.Set(x == 0 ? "abCD!" : x > 0 ? "a3" : "zÉ45X", out int p, out Hint h);
        return unchecked(Text(m.ToDisplayString()) * 31 + Result(ok, p, (int)h));
    }

    public static int MaskPassword(int x)
    {
        var m = new M("&&", '~', true);
        m.Set("a");
        m.IsPassword = x < 0;
        int h = (m.IsPassword ? 1000 : 0) + m[0] + m.PasswordChar;
        m.IsPassword = true;
        return h * 1000 + m.ToDisplayString()[0] + M.DefaultPasswordChar;
    }

    public static int MaskClassify(int x)
    {
        char c = x == 0 ? '\0' : x == -1 ? '\u0300' : x == 1 ? '\u0661' :
            x < 0 ? '\u2164' : '\u2605';
        return (M.IsValidInputChar(c) ? 1 : 0) + (M.IsValidMaskChar(c) ? 2 : 0)
            + (M.IsValidPasswordChar(c) ? 4 : 0) + M.InvalidIndex;
    }

    public static int MaskFind(int x)
    {
        var m = new M("X00-99");
        m.Set("1_-2");
        int h = m.FindAssignedEditPositionFrom(x, x >= 0);
        h = 7 * h + m.FindEditPositionFrom(x, x <= 0);
        h = 7 * h + m.FindNonEditPositionFrom(x, false);
        h = 7 * h + m.FindUnassignedEditPositionFrom(x, true);
        h = 7 * h + m.FindAssignedEditPositionInRange(-1, 9, x == 0);
        h = 7 * h + m.FindEditPositionInRange(1, 4, x <= 0);
        h = 7 * h + m.FindNonEditPositionInRange(0, 5, x >= 0);
        return 7 * h + m.FindUnassignedEditPositionInRange(x, 5, true);
    }

    public static int MaskEscapes(int x)
    {
        var m = new M("0-C");
        m.SkipLiterals = x >= 0;
        m.ResetOnPrompt = x < 0;
        m.ResetOnSpace = x == 0;
        m.Set("3");
        int h = (m.SkipLiterals ? 1 : 0) + (m.ResetOnSpace ? 2 : 0) + (m.ResetOnPrompt ? 4 : 0);
        h = h * 2 + (m.IsEditPosition(x) ? 1 : 0);
        h = h * 2 + (m.IsAvailablePosition(x) ? 1 : 0);
        h = h * 2 + (m.VerifyEscapeChar('-', 1) ? 1 : 0);
        h = h * 2 + (m.VerifyEscapeChar(' ', 2) ? 1 : 0);
        return h * 2 + (m.VerifyEscapeChar('_', 0) ? 1 : 0);
    }

    public static int MaskValidate(int x)
    {
        var m = new M("09#L?Aa&C", x < 0);
        m.ResetOnSpace = false;
        char c = x == 0 ? ' ' : x == -1 ? '\u0665' : x == 1 ? '+' : 'é';
        int h = 0;
        for (int i = 0; i < m.Length; ++i)
        {
            bool ok = m.VerifyChar(c, i, out var hint);
            if (M.GetOperationResultFromHint(hint) != ok) return -1000;
            h = unchecked(31 * h + (int)hint);
        }
        return h;
    }

    public static int MaskVerifyString(int x)
    {
        var m = new M("00-99");
        m.Set("12-3");
        var input = x < 0 ? "12-3a" : x == 0 ? "__-__" : "12";
        bool ok = m.VerifyString(input, out int p, out var hint);
        int h = (m.VerifyString("12") ? 1 : 0) + (m.VerifyString(null!) ? 2 : 0);
        return Result(ok, p, (int)hint) * 1000 + m[0] + h;
    }

    public static int MaskAppend(int x)
    {
        var m = new M("00-99");
        int h = (m.Add('1') ? 1 : 0) + (m.Add("2") ? 2 : 0);
        bool ok = m.Add(x < 0 ? '-' : '3', out int p, out Hint hint);
        h = h * 31 + Result(ok, p, (int)hint);
        ok = m.Add(x == 0 ? "4" : "45", out p, out hint);
        return unchecked((h * 31 + Result(ok, p, (int)hint)) * 31 + Text(m.ToDisplayString()));
    }

    public static int MaskRemoval(int x)
    {
        var m = new M("00-00");
        m.Set(x < 0 ? "1_-3" : x > 0 ? "1234" : "");
        bool ok = m.RemoveAt(1, 2, out int p, out var hint);
        int h = Result(ok, p, (int)hint);
        h = h * 10 + (m.RemoveAt(0) ? 1 : 0);
        h = h * 10 + (m.RemoveAt(1, 4) ? 1 : 0);
        return unchecked(h * 31 + Text(m.ToDisplayString()));
    }

    public static int MaskClear(int x)
    {
        var m = new M("00-00");
        if (x != 0) m.Set(x > 0 ? "1" : "1234");
        int h = m.Remove() ? 1 : 0;
        bool ok = m.Remove(out int p, out var hint);
        h = 31 * h + Result(ok, p, (int)hint);
        m.Clear(out hint);
        h = 31 * h + (int)hint;
        m.Set("12");
        m.Clear();
        return 31 * h + m.AssignedEditPositionCount;
    }

    public static int MaskInsert(int x)
    {
        var m = new M("00-0000");
        m.Set(x == 0 ? "1_-_2" : x > 0 ? "12-34" : "12");
        int h = (m.InsertAt('3', 1) ? 1 : 0) + (m.InsertAt("4", 0) ? 2 : 0);
        bool ok = m.InsertAt('5', 2, out int p, out var hint);
        h = h * 31 + Result(ok, p, (int)hint);
        ok = m.InsertAt("67", 1, out p, out hint);
        return unchecked((h * 31 + Result(ok, p, (int)hint)) * 31 + Text(m.ToDisplayString()));
    }

    public static int MaskReplace(int x)
    {
        var m = new M("00-00");
        int h = (m.Replace('3', 1) ? 1 : 0) + (m.Replace("4", 0) ? 2 : 0);
        bool ok = m.Replace(x < 0 ? '-' : '5', 2, out int p, out var hint);
        h = h * 31 + Result(ok, p, (int)hint);
        ok = m.Replace(x == 0 ? "" : "67", 1, out p, out hint);
        return unchecked((h * 31 + Result(ok, p, (int)hint)) * 31 + Text(m.ToDisplayString()));
    }

    public static int MaskSelection(int x)
    {
        var m = new M("00-0000");
        m.Set("1234");
        bool ok = m.Replace('2', 2, x == 0 ? 2 : 3, out int p, out var hint);
        int h = Result(ok, p, (int)hint);
        ok = m.Replace(x < 0 ? "1" : "156", 0, 1, out p, out hint);
        return unchecked((h * 31 + Result(ok, p, (int)hint)) * 31 + Text(m.ToDisplayString()));
    }

    public static int MaskInvalidMove(int x)
    {
        var m = new M("00L");
        m.Set("12a");
        bool ok = x < 0 ? m.InsertAt('3', 0, out int p, out var hint) :
            m.RemoveAt(0, x, out p, out hint);
        return unchecked(Text(m.ToDisplayString()) * 31 + Result(ok, p, (int)hint));
    }

    public static int MaskLiteralTail(int x)
    {
        var m = new M(x < 0 ? "0X" : "XX");
        bool ok = m.Replace('3', 1, out int p, out var hint);
        int h = Result(ok, p, (int)hint);
        ok = m.Replace("3", 1, out p, out hint);
        h = h * 31 + Result(ok, p, (int)hint);
        return h * 31 + (m.MaskCompleted ? 1 : 0) + (m.MaskFull ? 2 : 0);
    }

    public static int MaskResetOptions(int x)
    {
        var m = new M("&&", '\0', x <= 0);
        m.ResetOnPrompt = x == 0;
        bool ok = m.Set(x < 0 ? "_a" : "b_", out int p, out var hint);
        int h = Result(ok, p, (int)hint);
        m.PromptChar = '?';
        return unchecked(h * 31 + Text(m.ToDisplayString()));
    }

    public static int MaskErrors(int x)
    {
        try
        {
            var m = new M(x == 0 ? "" : x == 1 ? null! : "00");
            if (x == -1) m.PasswordChar = '_';
            if (x < 0) m.PromptChar = '\t';
            return m[x];
        }
        catch (ArgumentNullException) { return 1; }
        catch (ArgumentException ex) { return ex.ParamName == "mask" ? 2 : 3; }
        catch (InvalidOperationException) { return 4; }
        catch (IndexOutOfRangeException) { return 5; }
    }
}
