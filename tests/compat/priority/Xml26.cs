using System;
using System.Text;
using System.Xml;
using System.Xml.Schema;
using System.Xml.Xsl;

public static class Xml26Cases
{
    public static int ReaderDefaults(int x)
    {
        var r = new XmlReaderSettings();
        if (r.Async || !r.CheckCharacters || r.CloseInput || r.IgnoreComments ||
            r.IgnoreWhitespace || r.IgnoreProcessingInstructions) return ~x;
        return unchecked(x + r.LineNumberOffset + r.LinePositionOffset +
            (int)r.MaxCharactersInDocument + (int)r.MaxCharactersFromEntities +
            7 * (int)r.ConformanceLevel + 11 * (int)r.DtdProcessing +
            31 * (int)r.ValidationType + 101 * (int)r.ValidationFlags);
    }

    public static int ReaderClone(int x)
    {
        var r = new XmlReaderSettings();
        r.Async = true;
        r.CheckCharacters = false;
        r.CloseInput = true;
        r.IgnoreComments = x > 0;
        r.IgnoreWhitespace = x < 0;
        r.IgnoreProcessingInstructions = x == 0;
        r.LineNumberOffset = x;
        r.LinePositionOffset = ~x;
        r.MaxCharactersFromEntities = 5000000000L + x;
        r.MaxCharactersInDocument = long.MaxValue - (x & 255);
        r.DtdProcessing = DtdProcessing.Ignore;
        r.ConformanceLevel = ConformanceLevel.Fragment;
        r.ValidationType = ValidationType.Schema;
        r.ValidationFlags = (XmlSchemaValidationFlags)(x & 31);
        var other = r.Clone();
        r.Reset();
        if (r.Async || r.CloseInput || !r.CheckCharacters || r.MaxCharactersInDocument != 0 ||
            r.MaxCharactersFromEntities != 10000000 || r.LineNumberOffset != 0 ||
            r.DtdProcessing != DtdProcessing.Prohibit || r.ValidationType != ValidationType.None)
            return -1;
        if (!other.Async || other.CheckCharacters || !other.CloseInput ||
            other.MaxCharactersFromEntities != 5000000000L + x ||
            other.MaxCharactersInDocument != long.MaxValue - (x & 255)) return -2;
        return unchecked(other.LineNumberOffset * 31 + other.LinePositionOffset +
            (other.IgnoreComments ? 1 : 0) + (other.IgnoreWhitespace ? 2 : 0) +
            (other.IgnoreProcessingInstructions ? 4 : 0) + 8 * (int)other.DtdProcessing +
            32 * (int)other.ConformanceLevel + 128 * (int)other.ValidationType +
            1024 * (int)other.ValidationFlags);
    }

    public static int ReaderLimits(int x)
    {
        var r = new XmlReaderSettings();
        r.MaxCharactersInDocument = 1024;
        r.ValidationFlags = XmlSchemaValidationFlags.ReportValidationWarnings;
        try
        {
            if (x == 0) r.MaxCharactersInDocument = -1;
            else if (x == 1) r.MaxCharactersFromEntities = long.MinValue;
            else if (x == -1) r.ValidationFlags = (XmlSchemaValidationFlags)32;
            else if (x < 0) r.ValidationType = (ValidationType)5;
            else r.DtdProcessing = (DtdProcessing)3;
            return -1;
        }
        catch (ArgumentOutOfRangeException)
        {
            return (int)r.MaxCharactersInDocument + (int)r.MaxCharactersFromEntities +
                (int)r.ValidationFlags + (int)r.ValidationType + (int)r.DtdProcessing;
        }
    }

#pragma warning disable CS0618
    public static int ReaderDtd(int x)
    {
        var r = new XmlReaderSettings();
        r.DtdProcessing = DtdProcessing.Ignore;
        int result = r.ProhibitDtd ? 1 : 0;
        r.ProhibitDtd = x != 0;
        return result + (r.ProhibitDtd ? 2 : 0) + (int)r.DtdProcessing * 8;
    }
#pragma warning restore CS0618

    public static int WriterClone(int x)
    {
        var w = new XmlWriterSettings();
        w.Async = true;
        w.Indent = x != 0;
        w.IndentChars = x < 0 ? "" : "   ";
        w.NewLineChars = "\n";
        w.NewLineOnAttributes = true;
        w.NewLineHandling = NewLineHandling.Entitize;
        w.NamespaceHandling = NamespaceHandling.OmitDuplicates;
        w.ConformanceLevel = ConformanceLevel.Auto;
        w.CheckCharacters = false;
        w.OmitXmlDeclaration = true;
        w.WriteEndDocumentOnClose = false;
        w.DoNotEscapeUriAttributes = true;
        w.CloseOutput = true;
        var copy = w.Clone();
        w.Reset();
        if (w.Async || w.Indent || w.OmitXmlDeclaration || w.NewLineOnAttributes ||
            w.CloseOutput || !w.CheckCharacters || !w.WriteEndDocumentOnClose ||
            w.DoNotEscapeUriAttributes || w.IndentChars != "  " ||
            w.NewLineChars != Environment.NewLine || w.ConformanceLevel != ConformanceLevel.Document)
            return -1;
        if (!copy.Async || !copy.OmitXmlDeclaration || !copy.NewLineOnAttributes ||
            !copy.CloseOutput || copy.CheckCharacters || copy.WriteEndDocumentOnClose ||
            !copy.DoNotEscapeUriAttributes || copy.NewLineChars != "\n") return -2;
        return (copy.Indent ? 1 : 0) + copy.IndentChars.Length * 2 +
            16 * (int)copy.OutputMethod + 64 * (int)copy.NewLineHandling +
            256 * (int)copy.NamespaceHandling + 1024 * (int)copy.ConformanceLevel;
    }

    public static int WriterLimits(int x)
    {
        var w = new XmlWriterSettings();
        w.NewLineChars = "?";
        try
        {
            if (x == 0) w.IndentChars = null!;
            else if (x == 1) w.NewLineChars = null!;
            else if (x == -1) w.ConformanceLevel = (ConformanceLevel)(-1);
            else if (x < 0) w.NewLineHandling = (NewLineHandling)3;
            else w.NamespaceHandling = (NamespaceHandling)2;
            return -1;
        }
        catch (ArgumentNullException) { return w.IndentChars.Length * 11 + w.NewLineChars.Length; }
        catch (ArgumentOutOfRangeException)
        {
            return 100 + (int)w.ConformanceLevel + 4 * (int)w.NewLineHandling +
                16 * (int)w.NamespaceHandling;
        }
    }

    public static int WriterEncoding(int x)
    {
        var w = new XmlWriterSettings();
        int a = w.Encoding.CodePage;
        w.Encoding = x < 0 ? Encoding.ASCII : Encoding.Unicode;
        var copy = w.Clone();
        w.Encoding = null!;
        return a + 3 * copy.Encoding.GetByteCount("é") + (w.Encoding == null ? 1 : 0);
    }

    public static int SchemaOptions(int x)
    {
        var a = new XmlSchemaCompilationSettings();
        var b = new XmlSchemaCompilationSettings();
        var alias = x < 0 ? a : b;
        alias.EnableUpaCheck = x == 0;
        return (a.EnableUpaCheck ? 1 : 0) + (b.EnableUpaCheck ? 2 : 0);
    }

    // Only read or change the switch. No XSLT script is compiled or executed.
#pragma warning disable SYSLIB0062
    public static int TransformationOptions(int x)
    {
        var a = new XsltSettings();
        var b = new XsltSettings(x >= 0, x <= 0);
        var defaults = XsltSettings.Default;
        var trusted = XsltSettings.TrustedXslt;
        if (a.EnableDocumentFunction || a.EnableScript || defaults.EnableScript ||
            defaults.EnableDocumentFunction || !trusted.EnableDocumentFunction || !trusted.EnableScript)
            return -1;
        defaults.EnableDocumentFunction = true;
        trusted.EnableScript = false;
        if (XsltSettings.Default.EnableDocumentFunction || !XsltSettings.TrustedXslt.EnableScript)
            return -2;
        return (b.EnableDocumentFunction ? 1 : 0) + (b.EnableScript ? 2 : 0) +
            (defaults.EnableDocumentFunction ? 4 : 0) + (trusted.EnableScript ? 8 : 0);
    }

#pragma warning restore SYSLIB0062

    public static int DictionaryLimits(int x)
    {
        var q = new XmlDictionaryReaderQuotas();
        int sum = q.MaxArrayLength + q.MaxBytesPerRead + q.MaxDepth +
            q.MaxNameTableCharCount + q.MaxStringContentLength + (int)q.ModifiedQuotas;
        q.MaxDepth = 1 + (x & 31);
        q.MaxStringContentLength = 64;
        var copy = new XmlDictionaryReaderQuotas();
        copy.MaxNameTableCharCount = 1;
        q.CopyTo(copy);
        q.MaxArrayLength = 100;
        q.MaxBytesPerRead = 200;
        q.MaxNameTableCharCount = 300;
        return sum + copy.MaxDepth + copy.MaxStringContentLength + copy.MaxNameTableCharCount +
            q.MaxArrayLength + q.MaxBytesPerRead + q.MaxNameTableCharCount +
            (int)copy.ModifiedQuotas * 11 + (int)q.ModifiedQuotas * 101;
    }

    public static int DictionaryReadOnly(int x)
    {
        var q = new XmlDictionaryReaderQuotas();
        var max = XmlDictionaryReaderQuotas.Max;
        try
        {
            if (x == 0) q.CopyTo(null!);
            else if (x == 1) q.CopyTo(max);
            else if (x == -1) max.MaxDepth = 0;
            else if (x < 0) q.MaxArrayLength = 0;
            else q.MaxNameTableCharCount = -1;
            return -1;
        }
        catch (ArgumentNullException) { return 11; }
        catch (ArgumentOutOfRangeException) { return q.MaxArrayLength + (int)q.ModifiedQuotas; }
        catch (InvalidOperationException) { return max.MaxDepth ^ (int)max.ModifiedQuotas; }
    }
}
