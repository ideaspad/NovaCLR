using System;
using System.ComponentModel.DataAnnotations;
using System.Linq;

public static class Annotations32Cases
{
    private static int Text(string value)
    {
        if (value == null) return -1;
        int h = 7;
        for (int i = 0; i < value.Length; ++i) h = unchecked(31 * h + value[i]);
        return h;
    }

    public static int Context(int x)
    {
        var c = new ValidationContext(x);
        int h = c.ObjectType == typeof(int) ? 1 : 2;
        string initial = c.DisplayName;
        c.MemberName = x < 0 ? "Before" : "After";
        h = h * 10 + (initial == c.DisplayName ? 1 : 0);
        GC.Collect();
        return unchecked((int)c.ObjectInstance * 31 + h + c.MemberName.Length);
    }

    public static int ContextConstructors(int x)
    {
        var a = new ValidationContext("name", null);
        var b = new ValidationContext("name", null, null);
        var c = new ValidationContext("name", x == 0 ? "a" : "long", null, null);
        a.MemberName = "Length";
        b.DisplayName = "Value";
        return a.DisplayName.Length + b.DisplayName.Length * 10 + c.DisplayName.Length * 100
            + (c.GetService(typeof(int)) == null ? 1000 : 0);
    }

    public static int ContextErrors(int x)
    {
        try
        {
            var c = new ValidationContext(x == 0 ? null : "name", x == 1 ? null : x < 0 ? "" : "x", null, null);
            c.DisplayName = "";
            return 1;
        }
        catch (ArgumentNullException e) { return Text(e.ParamName); }
        catch (ArgumentException e) { return Text(e.ParamName) + 1; }
    }

    public static int Results(int x)
    {
        var a = new ValidationResult(x == 0 ? null : "first");
        string[] fields = { "one", "two" };
        var b = new ValidationResult("second", fields);
        b.ErrorMessage = x < 0 ? "changed" : a.ErrorMessage;
        int h = (a.MemberNames == null ? 0 : 1) + (b.MemberNames == null ? 0 : 2);
        return unchecked(Text(a.ToString()) * 31 + Text(b.ToString()) + h);
    }

    public static int Required(int x)
    {
        var a = new RequiredAttribute();
        var c = new ValidationContext("text");
        c.MemberName = x == 0 ? null : "Label";
        a.AllowEmptyStrings = x > 0;
        string text = x == 0 ? null : x == -1 ? "okay" : " \t";
        int h = a.IsValid(text) ? 10 : 20;
        var r = a.GetValidationResult(text, c);
        return r == ValidationResult.Success ? h : unchecked(Text(r.ErrorMessage) + h);
    }

    public static int Lengths(int x)
    {
        var a = new StringLengthAttribute(4);
        a.MinimumLength = 2;
        var b = new MinLengthAttribute(3);
        var c = new MaxLengthAttribute(3);
        var d = new LengthAttribute(1, 5);
        string s = x == 0 ? null : x == 1 ? "" : x == -1 ? "two" : x < 0 ? "hi" : "123456";
        int h = (a.IsValid(s) ? 1 : 0) + (b.IsValid(s) ? 2 : 0) +
            (c.IsValid(s) ? 4 : 0) + (d.IsValid(s) ? 8 : 0);
        return unchecked(h + Text(a.FormatErrorMessage("X")) + Text(b.FormatErrorMessage("Y")) * 31
            + Text(c.FormatErrorMessage("Z")) * 19 + Text(d.FormatErrorMessage("Count")) * 13);
    }

    public static int CustomMessage(int x)
    {
        ValidationAttribute a = new StringLengthAttribute(6) { MinimumLength = 2 };
        a.ErrorMessage = x < 0 ? "{{{0}}} {1} {2}" : "{0} [{2},{1}]";
        int h = unchecked(Text(a.ErrorMessage) + Text(a.FormatErrorMessage("Title")) * 31);
        a.ErrorMessageResourceName = "Message";
        a.ErrorMessageResourceType = typeof(string);
        return unchecked(h + a.ErrorMessageResourceName.Length + (a.ErrorMessageResourceType == typeof(string) ? 1 : 2));
    }

    public static int FormatChecks(int x)
    {
        string s = x == 0 ? null : x == 1 ? "a@b" : x == -1 ? "ftp://example" :
            x < 0 ? "e A==\t" : "http://a\n@b";
        var email = new EmailAddressAttribute();
        var url = new UrlAttribute();
        var encoded = new Base64StringAttribute();
        return (email.IsValid(s) ? 1 : 0) + (url.IsValid(s) ? 2 : 0) +
            (encoded.IsValid(s) ? 4 : 0) + Text(email.ErrorMessage);
    }

    public static int Extensions(int x)
    {
        var a = new FileExtensionsAttribute();
        if (x < 0) a.Extensions = " .Pdf, DOC ";
        string s = x == 0 ? null : x == 1 ? "a.PNG" : x == -1 ? "b.pdf" : "README";
        return unchecked(Text(a.Extensions) * 31 + Text(a.FormatErrorMessage("doc")) +
            (a.IsValid(s) ? 1 : 0));
    }

    public static int Range(int x)
    {
        var a = new RangeAttribute(-1, 1);
        a.MinimumIsExclusive = x < 0;
        a.MaximumIsExclusive = x == 1;
        int h = (a.MinimumIsExclusive ? 1 : 0) + (a.MaximumIsExclusive ? 2 : 0);
        h = h * 10 + (int)a.Minimum + 2 * (int)a.Maximum;
        h = h * 10 + (a.OperandType == typeof(int) ? 1 : 0) + (a.IsValid(x) ? 2 : 0);
        return unchecked(Text(a.FormatErrorMessage("score")) + h);
    }

    public static int TypedRange(int x)
    {
        var a = new RangeAttribute(typeof(int), "1", "100");
        a.ConvertValueInInvariantCulture = x >= 0;
        a.ParseLimitsInInvariantCulture = x < 0;
        string s = x == 0 ? "1" : x == 1 ? " +20 " : x == -1 ? "" : x < 0 ? "101" : "oops";
        int h = (a.ConvertValueInInvariantCulture ? 1 : 0) + (a.ParseLimitsInInvariantCulture ? 2 : 0);
        try { h = h * 10 + (a.IsValid(s) ? 1 : 0); }
        catch (ArgumentException e) { return Text(e.ParamName); }
        return h * 1000 + (int)a.Maximum + (int)a.Minimum;
    }

    public static int ValidateCalls(int x)
    {
        var a = new RequiredAttribute();
        var c = new ValidationContext("value");
        c.DisplayName = "Input";
        string s = x > 0 ? "ok" : null;
        try
        {
            if (x >= 0) a.Validate(s, "Field");
            if (x != 0) a.Validate(s, c);
            return 1;
        }
        catch (ValidationException e) { return Text(e.Message); }
    }

    public static int ValidateObjects(int x)
    {
        string input = x == 0 ? "left" : "right";
        var c = new ValidationContext(input);
        Validator.ValidateObject(input, c);
        Validator.ValidateObject(input, c, x >= 0);
        int h = (Validator.TryValidateObject(input, c, null) ? 1 : 0)
            + (Validator.TryValidateObject(input, c, null, x < 0) ? 2 : 0);
        try { Validator.ValidateObject(x < 0 ? null : "other", c); }
        catch (ArgumentException e) { return h + Text(e.ParamName); }
        return 0;
    }

    public static int ValidateProperties(int x)
    {
        var c = new ValidationContext("abc");
        c.MemberName = "Length";
        Validator.ValidateProperty(x, c);
        int h = Validator.TryValidateProperty(3, c, null) ? 100 : 200;
        c.MemberName = x == 0 ? null : x < 0 ? "Other" : "Length";
        try { Validator.ValidateProperty("wrong", c); }
        catch (ArgumentException e) { return h + Text(e.ParamName); }
        return 0;
    }

    public static int ValidateValues(int x)
    {
        var c = new ValidationContext("text");
        ValidationAttribute[] rules = { new MinLengthAttribute(2), new RequiredAttribute(), new MaxLengthAttribute(4) };
        string s = x == 0 ? null : x == 1 ? "1" : x == -1 ? "" : x < 0 ? "123" : "12345";
        int h = rules.Length * 10 + (rules[1].IsValid(s) ? 1 : 0);
        h = h * 10 + (Validator.TryValidateValue(s, c, null, rules) ? 1 : 0);
        try { Validator.ValidateValue(s, c, rules); }
        catch (ValidationException e) { return unchecked(Text(e.Message) * 31 + h); }
        return h;
    }

    public static int Names(int x)
    {
        string[] fields = { "First", "Second" };
        var result = new ValidationResult("problem", fields);
        fields[0] = x < 0 ? "Field" : "A";
        int h = result.MemberNames.Count() * 100 + result.MemberNames.First().Length * 10 +
            result.MemberNames.Last().Length;
        var empty = new ValidationResult(null);
        h += empty.MemberNames.FirstOrDefault() == null ? 1 : 2;
        h += empty.MemberNames.LastOrDefault() == null ? 4 : 8;
        var context = new ValidationContext("object");
        if (x != 0) context.MemberName = "Field";
        var failure = new RequiredAttribute().GetValidationResult(null, context);
        return h + (failure.MemberNames.Any() ? 1000 : 2000);
    }

    public static int Items(int x)
    {
        var c = new ValidationContext("sample");
        c.Items.Add("id", x);
        c.Items["state"] = 1;
        var copied = new ValidationContext("copy", c.Items);
        c.Items["id"] = 42;
        bool removed = c.Items.Remove("state");
        int h = (c.Items.ContainsKey("id") ? 1 : 0) + (removed ? 2 : 0) + (c.Items.IsReadOnly ? 4 : 0);
        c.Items.Clear();
        GC.Collect();
        return unchecked((int)copied.Items["id"] * 31 + h + 100 * copied.Items.Count + c.Items.Count);
    }

    public static int DataTypes(int x)
    {
        var a = new DataTypeAttribute(x < 0 ? DataType.Date : x > 0 ? DataType.Currency : DataType.Time);
        var b = new DataTypeAttribute(x < 0 ? "Flag" : "Label");
        int h = (int)a.DataType + b.CustomDataType.Length;
        h = h * 10 + (a.DisplayFormat.ApplyFormatInEditMode ? 1 : 0);
        h = h * 10 + (b.IsValid(x) ? 1 : 0);
        return unchecked(Text(a.DisplayFormat.DataFormatString) * 13 + h + Text(a.GetDataTypeName()) +
            Text(b.GetDataTypeName()) * 31);
    }

    public static int DataTypeErrors(int x)
    {
        try
        {
            if (x == 0) return new DataTypeAttribute(DataType.Custom).IsValid(null) ? 1 : 2;
            if (x < 0) return new DataTypeAttribute("  ").GetDataTypeName().Length;
            return new DataTypeAttribute((DataType)999).GetDataTypeName().Length;
        }
        catch (InvalidOperationException) { return 3; }
        catch (IndexOutOfRangeException) { return 4; }
    }

    public static int AllowedValues(int x)
    {
        object[] values = { 1, "blue", null };
        var allowed = new AllowedValuesAttribute(values);
        var denied = new DeniedValuesAttribute(-1, "red");
        values[0] = x;
        denied.Values[0] = x;
        GC.Collect();
        int h = (allowed.IsValid(x) ? 1 : 0) + (denied.IsValid(x) ? 2 : 0);
        h += (allowed.IsValid(null) ? 4 : 0) + (denied.IsValid(null) ? 8 : 0);
        h += (allowed.IsValid("blue") ? 16 : 0) + (denied.IsValid("red") ? 32 : 0);
        return h + allowed.Values.Length * 100;
    }

    public static int ValuesArrayRoots(int x)
    {
        ValidationAttribute[] rules = { new AllowedValuesAttribute(x, "other") };
        GC.Collect();
        var c = new ValidationContext("sample");
        return (Validator.TryValidateValue(x, c, null, rules) ? 1 : 0) +
            (Validator.TryValidateValue(0, c, null, rules) ? 2 : 0);
    }

    public static int InvalidConfiguration(int x)
    {
        try
        {
            if (x == 0) return new LengthAttribute(4, 1).IsValid("abc") ? 1 : 2;
            if (x == 1) return new StringLengthAttribute(-1).IsValid(null) ? 1 : 2;
            if (x == -1) return new RangeAttribute(5, 3).IsValid(4) ? 1 : 2;
            if (x < 0) return new MaxLengthAttribute(0).IsValid(null) ? 1 : 2;
            return new StringLengthAttribute(2).IsValid(x) ? 1 : 2;
        }
        catch (InvalidOperationException) { return 3; }
        catch (InvalidCastException) { return 4; }
    }
}
