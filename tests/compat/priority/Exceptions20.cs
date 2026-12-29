#nullable disable
// Each nested class forwards the actual protected constructor on its immediate base.
// Negative inputs pass null, zero passes an empty record, and positive inputs restore a snapshot.
#pragma warning disable SYSLIB0050, SYSLIB0051 // Direct checks of the legacy serialization contract.
using System;
using System.Runtime.Serialization;

public static class FrameworkExceptionCases
{

    private static int Signature(Exception error, Exception cause)
    {
        if (error.InnerException != cause) return -1;
        return error.HResult ^ Hash(error.Message);
    }
    public static int InteropCodes(int x)
    {
        var outer = new System.Runtime.InteropServices.ExternalException("outer", x);
        var com = new System.Runtime.InteropServices.COMException("com", x);
        var checkout = new System.ComponentModel.Design.CheckoutException("checkout", x);
        var io = new System.IO.IOException("io", x);
        var seh = new System.Runtime.InteropServices.SEHException("access");
        if (outer.ErrorCode != x || com.ErrorCode != x || io.HResult != x || checkout.ErrorCode != x) return -1;
        if (seh.CanResume()) return -2;
        return Signature(outer, null) + Signature(com, null) + Signature(io, null) + Signature(checkout, null);
    }
    public static int FileDetails(int x)
    {
        Exception cause = x > 0 ? new Exception("nested") : null;
        string file = x == 0 ? null : "lib.bin";
        var load = new System.IO.FileLoadException("load", file, cause);
        var absent = new System.IO.FileNotFoundException("missing", file, cause);
        if (load.FileName != file || absent.FileName != file || load.FusionLog != null || absent.FusionLog != null)
            return -1;
        var simple = new System.IO.FileNotFoundException("missing", file);
        var other = new System.IO.FileLoadException("load", file);
        if (simple.FileName != file || other.FileName != file) return -2;
        return Signature(load, cause) + Signature(absent, cause) + Hash(simple.Message) + Hash(other.Message);
    }
    public static int Recipient(int x)
    {
        Exception cause = x > 0 ? new Exception("nested") : null;
        string value = x == 0 ? null : "name";
        var failed = new System.Net.Mail.SmtpFailedRecipientException("missing", value, cause);
        var satellite = new System.Resources.MissingSatelliteAssemblyException("absent", value);
        if (satellite.CultureName != value || failed.FailedRecipient != value) return -1;
        return Signature(failed, cause) + Signature(satellite, null);
    }
    public static int Wrapper(int x)
    {
        Exception cause = x == 0 ? null : new ArgumentException("nested");
        var target = new System.Reflection.TargetInvocationException(cause);
        var channel = new System.Threading.Channels.ChannelClosedException(cause);
        var barrier = new System.Threading.BarrierPostPhaseException(cause);
        return Signature(target, cause) + Signature(channel, cause) + Signature(barrier, cause);
    }
    public static int Network(int x)
    {
        Exception cause = x == 0 ? null : new System.IO.IOException("nested", x);
        var http = new System.Net.Http.HttpRequestException("http", cause);
        var web = new System.Net.WebException("web", cause);
        return Signature(http, cause) + Signature(web, cause);
    }
    public static int Data(int x)
    {
        Exception cause = x == 0 ? null : new FormatException("nested");
        return Signature(new System.Data.DataException("data", cause), cause)
            + Signature(new System.Data.EvaluateException("eval", cause), cause)
            + Signature(new System.Data.InvalidExpressionException("expr", cause), cause)
            + Signature(new System.Data.SyntaxErrorException("syntax", cause), cause);
    }

    private static int Schema(System.Xml.Schema.XmlSchemaException error, Exception cause, int x)
    {
        if (error.LineNumber != x || error.LinePosition != 7) return -1;
        return Signature(error, cause) ^ Hash(error.SourceUri);
    }
    public static int Xml(int x)
    {
        var cause = new Exception("nested");
        var xml = new System.Xml.XmlException("xml", cause, x, 7);
        if (xml.LineNumber != x || xml.LinePosition != 7) return -2;
        var xslt = new System.Xml.Xsl.XsltException("transform");
        return (Signature(xml, cause) ^ Hash(xml.SourceUri))
            + Schema(new System.Xml.Schema.XmlSchemaException("schema", cause, x, 7), cause, x)
            + Schema(new System.Xml.Schema.XmlSchemaValidationException("validation", cause, x, 7), cause, x)
            + Schema(new System.Xml.Schema.XmlSchemaInferenceException("inference", cause, x, 7), cause, x)
            + xslt.LineNumber + xslt.LinePosition + Hash(xslt.SourceUri);
    }
    private static int Hash(string text)
    {
        int value = 17;
        if (text == null) return -1;
        for (int i = 0; i < text.Length; ++i) value = unchecked(value * 31 + text[i]);
        return value;
    }

    private static int Compare(Exception original, Exception restored, SerializationInfo info, int x)
    {
        if (original.HResult != restored.HResult || original.InnerException != restored.InnerException) return -9;
        if (original.Message != restored.Message || original.Source != restored.Source) return -10;
        if (info.GetInt32("HResult") != restored.HResult || info.GetString("Source") != restored.Source) return -11;
        return x == 1 ? info.MemberCount : Hash(restored.Message) ^ Hash(info.GetString("ClassName"));
    }

    private sealed class LocalKeyNotFoundException : System.Collections.Generic.KeyNotFoundException
    {
        public LocalKeyNotFoundException(string message) : base(message) { }
        public LocalKeyNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreKeyNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalKeyNotFoundException(info, default).HResult;
            var original = new LocalKeyNotFoundException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalKeyNotFoundException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalValidationException : System.ComponentModel.DataAnnotations.ValidationException
    {
        public LocalValidationException(string message) : base(message) { }
        public LocalValidationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreValidationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalValidationException(info, default).HResult;
            var original = new LocalValidationException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalValidationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalCheckoutException : System.ComponentModel.Design.CheckoutException
    {
        public LocalCheckoutException(string message) : base(message) { }
        public LocalCheckoutException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreCheckoutException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalCheckoutException(info, default).HResult;
            var original = new LocalCheckoutException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalCheckoutException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalConstraintException : System.Data.ConstraintException
    {
        public LocalConstraintException(string message) : base(message) { }
        public LocalConstraintException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreConstraintException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalConstraintException(info, default).HResult;
            var original = new LocalConstraintException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalConstraintException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalDataException : System.Data.DataException
    {
        public LocalDataException(string message) : base(message) { }
        public LocalDataException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreDataException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalDataException(info, default).HResult;
            var original = new LocalDataException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalDataException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalDeletedRowInaccessibleException : System.Data.DeletedRowInaccessibleException
    {
        public LocalDeletedRowInaccessibleException(string message) : base(message) { }
        public LocalDeletedRowInaccessibleException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreDeletedRowInaccessibleException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalDeletedRowInaccessibleException(info, default).HResult;
            var original = new LocalDeletedRowInaccessibleException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalDeletedRowInaccessibleException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalDuplicateNameException : System.Data.DuplicateNameException
    {
        public LocalDuplicateNameException(string message) : base(message) { }
        public LocalDuplicateNameException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreDuplicateNameException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalDuplicateNameException(info, default).HResult;
            var original = new LocalDuplicateNameException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalDuplicateNameException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalEvaluateException : System.Data.EvaluateException
    {
        public LocalEvaluateException(string message) : base(message) { }
        public LocalEvaluateException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreEvaluateException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalEvaluateException(info, default).HResult;
            var original = new LocalEvaluateException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalEvaluateException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInRowChangingEventException : System.Data.InRowChangingEventException
    {
        public LocalInRowChangingEventException(string message) : base(message) { }
        public LocalInRowChangingEventException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInRowChangingEventException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInRowChangingEventException(info, default).HResult;
            var original = new LocalInRowChangingEventException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInRowChangingEventException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInvalidConstraintException : System.Data.InvalidConstraintException
    {
        public LocalInvalidConstraintException(string message) : base(message) { }
        public LocalInvalidConstraintException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidConstraintException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidConstraintException(info, default).HResult;
            var original = new LocalInvalidConstraintException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidConstraintException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInvalidExpressionException : System.Data.InvalidExpressionException
    {
        public LocalInvalidExpressionException(string message) : base(message) { }
        public LocalInvalidExpressionException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidExpressionException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidExpressionException(info, default).HResult;
            var original = new LocalInvalidExpressionException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidExpressionException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalMissingPrimaryKeyException : System.Data.MissingPrimaryKeyException
    {
        public LocalMissingPrimaryKeyException(string message) : base(message) { }
        public LocalMissingPrimaryKeyException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreMissingPrimaryKeyException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMissingPrimaryKeyException(info, default).HResult;
            var original = new LocalMissingPrimaryKeyException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalMissingPrimaryKeyException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalNoNullAllowedException : System.Data.NoNullAllowedException
    {
        public LocalNoNullAllowedException(string message) : base(message) { }
        public LocalNoNullAllowedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreNoNullAllowedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalNoNullAllowedException(info, default).HResult;
            var original = new LocalNoNullAllowedException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalNoNullAllowedException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalReadOnlyException : System.Data.ReadOnlyException
    {
        public LocalReadOnlyException(string message) : base(message) { }
        public LocalReadOnlyException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreReadOnlyException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalReadOnlyException(info, default).HResult;
            var original = new LocalReadOnlyException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalReadOnlyException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalRowNotInTableException : System.Data.RowNotInTableException
    {
        public LocalRowNotInTableException(string message) : base(message) { }
        public LocalRowNotInTableException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreRowNotInTableException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalRowNotInTableException(info, default).HResult;
            var original = new LocalRowNotInTableException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalRowNotInTableException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSqlTypeException : System.Data.SqlTypes.SqlTypeException
    {
        public LocalSqlTypeException(string message) : base(message) { }
        public LocalSqlTypeException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSqlTypeException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSqlTypeException(info, default).HResult;
            var original = new LocalSqlTypeException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSqlTypeException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalStrongTypingException : System.Data.StrongTypingException
    {
        public LocalStrongTypingException(string message) : base(message) { }
        public LocalStrongTypingException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreStrongTypingException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalStrongTypingException(info, default).HResult;
            var original = new LocalStrongTypingException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalStrongTypingException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSyntaxErrorException : System.Data.SyntaxErrorException
    {
        public LocalSyntaxErrorException(string message) : base(message) { }
        public LocalSyntaxErrorException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSyntaxErrorException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSyntaxErrorException(info, default).HResult;
            var original = new LocalSyntaxErrorException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSyntaxErrorException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalVersionNotFoundException : System.Data.VersionNotFoundException
    {
        public LocalVersionNotFoundException(string message) : base(message) { }
        public LocalVersionNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreVersionNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalVersionNotFoundException(info, default).HResult;
            var original = new LocalVersionNotFoundException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalVersionNotFoundException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalEventSourceException : System.Diagnostics.Tracing.EventSourceException
    {
        public LocalEventSourceException(string message) : base(message) { }
        public LocalEventSourceException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreEventSourceException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalEventSourceException(info, default).HResult;
            var original = new LocalEventSourceException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalEventSourceException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalDllNotFoundException : System.DllNotFoundException
    {
        public LocalDllNotFoundException(string message) : base(message) { }
        public LocalDllNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreDllNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalDllNotFoundException(info, default).HResult;
            var original = new LocalDllNotFoundException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalDllNotFoundException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalAsnContentException : System.Formats.Asn1.AsnContentException
    {
        public LocalAsnContentException(string message) : base(message) { }
        public LocalAsnContentException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreAsnContentException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalAsnContentException(info, default).HResult;
            var original = new LocalAsnContentException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalAsnContentException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalCultureNotFoundException : System.Globalization.CultureNotFoundException
    {
        public LocalCultureNotFoundException(string message) : base(message) { }
        public LocalCultureNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreCultureNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalCultureNotFoundException(info, default).HResult;
            var original = new LocalCultureNotFoundException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalCultureNotFoundException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalDirectoryNotFoundException : System.IO.DirectoryNotFoundException
    {
        public LocalDirectoryNotFoundException(string message) : base(message) { }
        public LocalDirectoryNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreDirectoryNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalDirectoryNotFoundException(info, default).HResult;
            var original = new LocalDirectoryNotFoundException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalDirectoryNotFoundException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalDriveNotFoundException : System.IO.DriveNotFoundException
    {
        public LocalDriveNotFoundException(string message) : base(message) { }
        public LocalDriveNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreDriveNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalDriveNotFoundException(info, default).HResult;
            var original = new LocalDriveNotFoundException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalDriveNotFoundException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalEndOfStreamException : System.IO.EndOfStreamException
    {
        public LocalEndOfStreamException(string message) : base(message) { }
        public LocalEndOfStreamException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreEndOfStreamException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalEndOfStreamException(info, default).HResult;
            var original = new LocalEndOfStreamException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalEndOfStreamException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalFileLoadException : System.IO.FileLoadException
    {
        public LocalFileLoadException(string message) : base(message) { }
        public LocalFileLoadException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreFileLoadException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalFileLoadException(info, default).HResult;
            var original = new LocalFileLoadException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalFileLoadException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalFileNotFoundException : System.IO.FileNotFoundException
    {
        public LocalFileNotFoundException(string message) : base(message) { }
        public LocalFileNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreFileNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalFileNotFoundException(info, default).HResult;
            var original = new LocalFileNotFoundException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalFileNotFoundException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalIOException : System.IO.IOException
    {
        public LocalIOException(string message) : base(message) { }
        public LocalIOException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreIOException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalIOException(info, default).HResult;
            var original = new LocalIOException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalIOException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInternalBufferOverflowException : System.IO.InternalBufferOverflowException
    {
        public LocalInternalBufferOverflowException(string message) : base(message) { }
        public LocalInternalBufferOverflowException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInternalBufferOverflowException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInternalBufferOverflowException(info, default).HResult;
            var original = new LocalInternalBufferOverflowException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInternalBufferOverflowException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalIsolatedStorageException : System.IO.IsolatedStorage.IsolatedStorageException
    {
        public LocalIsolatedStorageException(string message) : base(message) { }
        public LocalIsolatedStorageException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreIsolatedStorageException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalIsolatedStorageException(info, default).HResult;
            var original = new LocalIsolatedStorageException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalIsolatedStorageException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalPathTooLongException : System.IO.PathTooLongException
    {
        public LocalPathTooLongException(string message) : base(message) { }
        public LocalPathTooLongException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestorePathTooLongException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalPathTooLongException(info, default).HResult;
            var original = new LocalPathTooLongException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalPathTooLongException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalCookieException : System.Net.CookieException
    {
        public LocalCookieException(string message) : base(message) { }
        public LocalCookieException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreCookieException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalCookieException(info, default).HResult;
            var original = new LocalCookieException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalCookieException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSmtpException : System.Net.Mail.SmtpException
    {
        public LocalSmtpException(string message) : base(message) { }
        public LocalSmtpException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreSmtpException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSmtpException(info, default).HResult;
            var original = new LocalSmtpException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalSmtpException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSmtpFailedRecipientException : System.Net.Mail.SmtpFailedRecipientException
    {
        public LocalSmtpFailedRecipientException(string message) : base(message) { }
        public LocalSmtpFailedRecipientException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreSmtpFailedRecipientException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSmtpFailedRecipientException(info, default).HResult;
            var original = new LocalSmtpFailedRecipientException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalSmtpFailedRecipientException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSmtpFailedRecipientsException : System.Net.Mail.SmtpFailedRecipientsException
    {
        public LocalSmtpFailedRecipientsException(string message) : base(message) { }
        public LocalSmtpFailedRecipientsException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreSmtpFailedRecipientsException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSmtpFailedRecipientsException(info, default).HResult;
            var original = new LocalSmtpFailedRecipientsException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalSmtpFailedRecipientsException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalPingException : System.Net.NetworkInformation.PingException
    {
        public LocalPingException(string message) : base(message) { }
        public LocalPingException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestorePingException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalPingException(info, default).HResult;
            var original = new LocalPingException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalPingException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalProtocolViolationException : System.Net.ProtocolViolationException
    {
        public LocalProtocolViolationException(string message) : base(message) { }
        public LocalProtocolViolationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreProtocolViolationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalProtocolViolationException(info, default).HResult;
            var original = new LocalProtocolViolationException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalProtocolViolationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalWebException : System.Net.WebException
    {
        public LocalWebException(string message) : base(message) { }
        public LocalWebException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreWebException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalWebException(info, default).HResult;
            var original = new LocalWebException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalWebException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalCustomAttributeFormatException : System.Reflection.CustomAttributeFormatException
    {
        public LocalCustomAttributeFormatException(string message) : base(message) { }
        public LocalCustomAttributeFormatException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreCustomAttributeFormatException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalCustomAttributeFormatException(info, default).HResult;
            var original = new LocalCustomAttributeFormatException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalCustomAttributeFormatException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInvalidFilterCriteriaException : System.Reflection.InvalidFilterCriteriaException
    {
        public LocalInvalidFilterCriteriaException(string message) : base(message) { }
        public LocalInvalidFilterCriteriaException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidFilterCriteriaException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidFilterCriteriaException(info, default).HResult;
            var original = new LocalInvalidFilterCriteriaException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidFilterCriteriaException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalImageFormatLimitationException : System.Reflection.Metadata.ImageFormatLimitationException
    {
        public LocalImageFormatLimitationException(string message) : base(message) { }
        public LocalImageFormatLimitationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreImageFormatLimitationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalImageFormatLimitationException(info, default).HResult;
            var original = new LocalImageFormatLimitationException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalImageFormatLimitationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalTargetException : System.Reflection.TargetException
    {
        public LocalTargetException(string message) : base(message) { }
        public LocalTargetException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTargetException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTargetException(info, default).HResult;
            var original = new LocalTargetException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTargetException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalMissingManifestResourceException : System.Resources.MissingManifestResourceException
    {
        public LocalMissingManifestResourceException(string message) : base(message) { }
        public LocalMissingManifestResourceException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreMissingManifestResourceException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMissingManifestResourceException(info, default).HResult;
            var original = new LocalMissingManifestResourceException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalMissingManifestResourceException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalMissingSatelliteAssemblyException : System.Resources.MissingSatelliteAssemblyException
    {
        public LocalMissingSatelliteAssemblyException(string message) : base(message) { }
        public LocalMissingSatelliteAssemblyException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreMissingSatelliteAssemblyException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMissingSatelliteAssemblyException(info, default).HResult;
            var original = new LocalMissingSatelliteAssemblyException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalMissingSatelliteAssemblyException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalCOMException : System.Runtime.InteropServices.COMException
    {
        public LocalCOMException(string message) : base(message) { }
        public LocalCOMException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreCOMException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalCOMException(info, default).HResult;
            var original = new LocalCOMException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalCOMException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalExternalException : System.Runtime.InteropServices.ExternalException
    {
        public LocalExternalException(string message) : base(message) { }
        public LocalExternalException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreExternalException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalExternalException(info, default).HResult;
            var original = new LocalExternalException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalExternalException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInvalidComObjectException : System.Runtime.InteropServices.InvalidComObjectException
    {
        public LocalInvalidComObjectException(string message) : base(message) { }
        public LocalInvalidComObjectException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidComObjectException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidComObjectException(info, default).HResult;
            var original = new LocalInvalidComObjectException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidComObjectException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInvalidOleVariantTypeException : System.Runtime.InteropServices.InvalidOleVariantTypeException
    {
        public LocalInvalidOleVariantTypeException(string message) : base(message) { }
        public LocalInvalidOleVariantTypeException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidOleVariantTypeException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidOleVariantTypeException(info, default).HResult;
            var original = new LocalInvalidOleVariantTypeException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidOleVariantTypeException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalMarshalDirectiveException : System.Runtime.InteropServices.MarshalDirectiveException
    {
        public LocalMarshalDirectiveException(string message) : base(message) { }
        public LocalMarshalDirectiveException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreMarshalDirectiveException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMarshalDirectiveException(info, default).HResult;
            var original = new LocalMarshalDirectiveException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalMarshalDirectiveException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSEHException : System.Runtime.InteropServices.SEHException
    {
        public LocalSEHException(string message) : base(message) { }
        public LocalSEHException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSEHException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSEHException(info, default).HResult;
            var original = new LocalSEHException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSEHException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSafeArrayRankMismatchException : System.Runtime.InteropServices.SafeArrayRankMismatchException
    {
        public LocalSafeArrayRankMismatchException(string message) : base(message) { }
        public LocalSafeArrayRankMismatchException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSafeArrayRankMismatchException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSafeArrayRankMismatchException(info, default).HResult;
            var original = new LocalSafeArrayRankMismatchException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSafeArrayRankMismatchException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSafeArrayTypeMismatchException : System.Runtime.InteropServices.SafeArrayTypeMismatchException
    {
        public LocalSafeArrayTypeMismatchException(string message) : base(message) { }
        public LocalSafeArrayTypeMismatchException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSafeArrayTypeMismatchException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSafeArrayTypeMismatchException(info, default).HResult;
            var original = new LocalSafeArrayTypeMismatchException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSafeArrayTypeMismatchException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInvalidDataContractException : System.Runtime.Serialization.InvalidDataContractException
    {
        public LocalInvalidDataContractException(string message) : base(message) { }
        public LocalInvalidDataContractException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidDataContractException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidDataContractException(info, default).HResult;
            var original = new LocalInvalidDataContractException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidDataContractException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSerializationException : System.Runtime.Serialization.SerializationException
    {
        public LocalSerializationException(string message) : base(message) { }
        public LocalSerializationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSerializationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSerializationException(info, default).HResult;
            var original = new LocalSerializationException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSerializationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalAuthenticationException : System.Security.Authentication.AuthenticationException
    {
        public LocalAuthenticationException(string message) : base(message) { }
        public LocalAuthenticationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreAuthenticationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalAuthenticationException(info, default).HResult;
            var original = new LocalAuthenticationException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalAuthenticationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalInvalidCredentialException : System.Security.Authentication.InvalidCredentialException
    {
        public LocalInvalidCredentialException(string message) : base(message) { }
        public LocalInvalidCredentialException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidCredentialException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidCredentialException(info, default).HResult;
            var original = new LocalInvalidCredentialException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidCredentialException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalCryptographicException : System.Security.Cryptography.CryptographicException
    {
        public LocalCryptographicException(string message) : base(message) { }
        public LocalCryptographicException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreCryptographicException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalCryptographicException(info, default).HResult;
            var original = new LocalCryptographicException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalCryptographicException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalCryptographicUnexpectedOperationException : System.Security.Cryptography.CryptographicUnexpectedOperationException
    {
        public LocalCryptographicUnexpectedOperationException(string message) : base(message) { }
        public LocalCryptographicUnexpectedOperationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreCryptographicUnexpectedOperationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalCryptographicUnexpectedOperationException(info, default).HResult;
            var original = new LocalCryptographicUnexpectedOperationException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalCryptographicUnexpectedOperationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSecurityException : System.Security.SecurityException
    {
        public LocalSecurityException(string message) : base(message) { }
        public LocalSecurityException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreSecurityException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSecurityException(info, default).HResult;
            var original = new LocalSecurityException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalSecurityException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalVerificationException : System.Security.VerificationException
    {
        public LocalVerificationException(string message) : base(message) { }
        public LocalVerificationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreVerificationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalVerificationException(info, default).HResult;
            var original = new LocalVerificationException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalVerificationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalJsonException : System.Text.Json.JsonException
    {
        public LocalJsonException(string message) : base(message) { }
        public LocalJsonException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreJsonException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalJsonException(info, default).HResult;
            var original = new LocalJsonException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalJsonException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalRegexMatchTimeoutException : System.Text.RegularExpressions.RegexMatchTimeoutException
    {
        public LocalRegexMatchTimeoutException(string message) : base(message) { }
        public LocalRegexMatchTimeoutException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreRegexMatchTimeoutException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalRegexMatchTimeoutException(info, default).HResult;
            var original = new LocalRegexMatchTimeoutException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalRegexMatchTimeoutException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException error) { return x == 0 ? 11 : Hash(error.Message); }
    }

    private sealed class LocalAbandonedMutexException : System.Threading.AbandonedMutexException
    {
        public LocalAbandonedMutexException(string message) : base(message) { }
        public LocalAbandonedMutexException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreAbandonedMutexException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalAbandonedMutexException(info, default).HResult;
            var original = new LocalAbandonedMutexException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalAbandonedMutexException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalBarrierPostPhaseException : System.Threading.BarrierPostPhaseException
    {
        public LocalBarrierPostPhaseException(string message) : base(message) { }
        public LocalBarrierPostPhaseException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreBarrierPostPhaseException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalBarrierPostPhaseException(info, default).HResult;
            var original = new LocalBarrierPostPhaseException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalBarrierPostPhaseException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalChannelClosedException : System.Threading.Channels.ChannelClosedException
    {
        public LocalChannelClosedException(string message) : base(message) { }
        public LocalChannelClosedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreChannelClosedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalChannelClosedException(info, default).HResult;
            var original = new LocalChannelClosedException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalChannelClosedException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalLockRecursionException : System.Threading.LockRecursionException
    {
        public LocalLockRecursionException(string message) : base(message) { }
        public LocalLockRecursionException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreLockRecursionException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalLockRecursionException(info, default).HResult;
            var original = new LocalLockRecursionException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalLockRecursionException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSemaphoreFullException : System.Threading.SemaphoreFullException
    {
        public LocalSemaphoreFullException(string message) : base(message) { }
        public LocalSemaphoreFullException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSemaphoreFullException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSemaphoreFullException(info, default).HResult;
            var original = new LocalSemaphoreFullException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSemaphoreFullException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalSynchronizationLockException : System.Threading.SynchronizationLockException
    {
        public LocalSynchronizationLockException(string message) : base(message) { }
        public LocalSynchronizationLockException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSynchronizationLockException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSynchronizationLockException(info, default).HResult;
            var original = new LocalSynchronizationLockException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSynchronizationLockException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalTaskCanceledException : System.Threading.Tasks.TaskCanceledException
    {
        public LocalTaskCanceledException(string message) : base(message) { }
        public LocalTaskCanceledException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTaskCanceledException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTaskCanceledException(info, default).HResult;
            var original = new LocalTaskCanceledException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTaskCanceledException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalTaskSchedulerException : System.Threading.Tasks.TaskSchedulerException
    {
        public LocalTaskSchedulerException(string message) : base(message) { }
        public LocalTaskSchedulerException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTaskSchedulerException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTaskSchedulerException(info, default).HResult;
            var original = new LocalTaskSchedulerException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTaskSchedulerException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalThreadInterruptedException : System.Threading.ThreadInterruptedException
    {
        public LocalThreadInterruptedException(string message) : base(message) { }
        public LocalThreadInterruptedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreThreadInterruptedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalThreadInterruptedException(info, default).HResult;
            var original = new LocalThreadInterruptedException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalThreadInterruptedException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalThreadStateException : System.Threading.ThreadStateException
    {
        public LocalThreadStateException(string message) : base(message) { }
        public LocalThreadStateException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreThreadStateException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalThreadStateException(info, default).HResult;
            var original = new LocalThreadStateException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalThreadStateException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalWaitHandleCannotBeOpenedException : System.Threading.WaitHandleCannotBeOpenedException
    {
        public LocalWaitHandleCannotBeOpenedException(string message) : base(message) { }
        public LocalWaitHandleCannotBeOpenedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreWaitHandleCannotBeOpenedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalWaitHandleCannotBeOpenedException(info, default).HResult;
            var original = new LocalWaitHandleCannotBeOpenedException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalWaitHandleCannotBeOpenedException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalTransactionAbortedException : System.Transactions.TransactionAbortedException
    {
        public LocalTransactionAbortedException(string message) : base(message) { }
        public LocalTransactionAbortedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTransactionAbortedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTransactionAbortedException(info, default).HResult;
            var original = new LocalTransactionAbortedException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTransactionAbortedException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalTransactionException : System.Transactions.TransactionException
    {
        public LocalTransactionException(string message) : base(message) { }
        public LocalTransactionException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTransactionException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTransactionException(info, default).HResult;
            var original = new LocalTransactionException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTransactionException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalTransactionInDoubtException : System.Transactions.TransactionInDoubtException
    {
        public LocalTransactionInDoubtException(string message) : base(message) { }
        public LocalTransactionInDoubtException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTransactionInDoubtException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTransactionInDoubtException(info, default).HResult;
            var original = new LocalTransactionInDoubtException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTransactionInDoubtException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalTransactionManagerCommunicationException : System.Transactions.TransactionManagerCommunicationException
    {
        public LocalTransactionManagerCommunicationException(string message) : base(message) { }
        public LocalTransactionManagerCommunicationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTransactionManagerCommunicationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTransactionManagerCommunicationException(info, default).HResult;
            var original = new LocalTransactionManagerCommunicationException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTransactionManagerCommunicationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalTransactionPromotionException : System.Transactions.TransactionPromotionException
    {
        public LocalTransactionPromotionException(string message) : base(message) { }
        public LocalTransactionPromotionException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTransactionPromotionException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTransactionPromotionException(info, default).HResult;
            var original = new LocalTransactionPromotionException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTransactionPromotionException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalUriFormatException : System.UriFormatException
    {
        public LocalUriFormatException(string message) : base(message) { }
        public LocalUriFormatException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreUriFormatException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalUriFormatException(info, default).HResult;
            var original = new LocalUriFormatException("detail");
            original.Source = "source";
            original.GetObjectData(info, default);
            return Compare(original, new LocalUriFormatException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalXmlSchemaException : System.Xml.Schema.XmlSchemaException
    {
        public LocalXmlSchemaException(string message) : base(message) { }
        public LocalXmlSchemaException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreXmlSchemaException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalXmlSchemaException(info, default).HResult;
            var original = new LocalXmlSchemaException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalXmlSchemaException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalXmlSchemaInferenceException : System.Xml.Schema.XmlSchemaInferenceException
    {
        public LocalXmlSchemaInferenceException(string message) : base(message) { }
        public LocalXmlSchemaInferenceException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreXmlSchemaInferenceException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalXmlSchemaInferenceException(info, default).HResult;
            var original = new LocalXmlSchemaInferenceException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalXmlSchemaInferenceException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalXmlSchemaValidationException : System.Xml.Schema.XmlSchemaValidationException
    {
        public LocalXmlSchemaValidationException(string message) : base(message) { }
        public LocalXmlSchemaValidationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreXmlSchemaValidationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalXmlSchemaValidationException(info, default).HResult;
            var original = new LocalXmlSchemaValidationException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalXmlSchemaValidationException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalXPathException : System.Xml.XPath.XPathException
    {
        public LocalXPathException(string message) : base(message) { }
        public LocalXPathException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreXPathException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalXPathException(info, default).HResult;
            var original = new LocalXPathException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalXPathException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalXmlException : System.Xml.XmlException
    {
        public LocalXmlException(string message) : base(message) { }
        public LocalXmlException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreXmlException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalXmlException(info, default).HResult;
            var original = new LocalXmlException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalXmlException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalXsltCompileException : System.Xml.Xsl.XsltCompileException
    {
        public LocalXsltCompileException(string message) : base(message) { }
        public LocalXsltCompileException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreXsltCompileException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalXsltCompileException(info, default).HResult;
            var original = new LocalXsltCompileException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalXsltCompileException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }

    private sealed class LocalXsltException : System.Xml.Xsl.XsltException
    {
        public LocalXsltException(string message) : base(message) { }
        public LocalXsltException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreXsltException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalXsltException(info, default).HResult;
            var original = new LocalXsltException("detail");
            original.Source = "source";
            original.Save(info);
            return Compare(original, new LocalXsltException(info, default), info, x);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -12; }
        catch (SerializationException) { return x == 0 ? 11 : -13; }
    }
}
