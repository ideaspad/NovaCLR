#nullable disable
#pragma warning disable SYSLIB0050, SYSLIB0051 // Exercise the legacy .NET 10 contracts directly.
using System;
using System.Runtime.Serialization;
using Microsoft.CSharp.RuntimeBinder;

public static class ExceptionSerializationCases
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int value = 17;
        for (int i = 0; i < text.Length; i++) value = unchecked(value * 31 + text[i]);
        return value;
    }

    private static int Compare(Exception original, Exception restored, SerializationInfo info)
    {
        if (original.HResult != restored.HResult || info.GetInt32("HResult") != original.HResult) return -1;
        if (original.Message != restored.Message || original.InnerException != restored.InnerException) return -2;
        if (original.HelpLink != restored.HelpLink || original.Source != restored.Source) return -3;
        return unchecked(Hash(restored.Message) * 31 + info.MemberCount + Hash(info.GetString("ClassName")));
    }

    public static int Binder(int x)
    {
        try
        {
            if (x == 0) throw new RuntimeBinderException();
            if (x > 0) throw new RuntimeBinderException("binder");
            throw new RuntimeBinderException("outer", new Exception("cause"));
        }
        catch (RuntimeBinderException error) { return Hash(error.Message) ^ error.HResult; }
    }

    public static int InternalCompiler(int x)
    {
        try
        {
            if (x == 0) throw new RuntimeBinderInternalCompilerException();
            if (x > 0) throw new RuntimeBinderInternalCompilerException("compiler");
            throw new RuntimeBinderInternalCompilerException("outer", new Exception("cause"));
        }
        catch (RuntimeBinderInternalCompilerException error) { return Hash(error.Message) ^ error.HResult; }
    }

    public static int Duplicate(int x)
    {
        var error = new Exception("error");
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        error.GetObjectData(info, default);
        try { error.GetObjectData(info, default); }
        catch (SerializationException) { return Hash(info.GetString("Message")) ^ info.MemberCount; }
        return -1;
    }

    public static int Number(int x)
    {
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        var error = new NotFiniteNumberException("not finite", x);
        error.GetObjectData(info, default);
        return (int)info.GetDouble("OffendingNumber");
    }

    public static int RejectNull(int x)
    {
        try { new ArgumentException("text").GetObjectData(null, default); }
        catch (ArgumentNullException error) { return Hash(error.ParamName) ^ x; }
        return -1;
    }

    private sealed class LocalRuntimeBinderException : Microsoft.CSharp.RuntimeBinder.RuntimeBinderException
    {
        public LocalRuntimeBinderException(string message, Exception inner) : base(message, inner) { }
        public LocalRuntimeBinderException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreRuntimeBinderException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalRuntimeBinderException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalRuntimeBinderException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalRuntimeBinderException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalRuntimeBinderInternalCompilerException : Microsoft.CSharp.RuntimeBinder.RuntimeBinderInternalCompilerException
    {
        public LocalRuntimeBinderInternalCompilerException(string message, Exception inner) : base(message, inner) { }
        public LocalRuntimeBinderInternalCompilerException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreRuntimeBinderInternalCompilerException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalRuntimeBinderInternalCompilerException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalRuntimeBinderInternalCompilerException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalRuntimeBinderInternalCompilerException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalAccessViolationException : System.AccessViolationException
    {
        public LocalAccessViolationException(string message, Exception inner) : base(message, inner) { }
        public LocalAccessViolationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreAccessViolationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalAccessViolationException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalAccessViolationException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalAccessViolationException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalAggregateException : System.AggregateException
    {
        public LocalAggregateException(string message) : base(message) { }
        public LocalAggregateException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreAggregateException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalAggregateException(info, default).HResult;
            var original = new LocalAggregateException("detail");
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalAggregateException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalAppDomainUnloadedException : System.AppDomainUnloadedException
    {
        public LocalAppDomainUnloadedException(string message, Exception inner) : base(message, inner) { }
        public LocalAppDomainUnloadedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreAppDomainUnloadedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalAppDomainUnloadedException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalAppDomainUnloadedException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalAppDomainUnloadedException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalApplicationException : System.ApplicationException
    {
        public LocalApplicationException(string message, Exception inner) : base(message, inner) { }
        public LocalApplicationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreApplicationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalApplicationException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalApplicationException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalApplicationException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalArgumentException : System.ArgumentException
    {
        public LocalArgumentException(string message, Exception inner) : base(message, inner) { }
        public LocalArgumentException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreArgumentException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalArgumentException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalArgumentException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalArgumentException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalArgumentNullException : System.ArgumentNullException
    {
        public LocalArgumentNullException(string message, Exception inner) : base(message, inner) { }
        public LocalArgumentNullException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreArgumentNullException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalArgumentNullException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalArgumentNullException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalArgumentNullException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalArgumentOutOfRangeException : System.ArgumentOutOfRangeException
    {
        public LocalArgumentOutOfRangeException(string message, Exception inner) : base(message, inner) { }
        public LocalArgumentOutOfRangeException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreArgumentOutOfRangeException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalArgumentOutOfRangeException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalArgumentOutOfRangeException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalArgumentOutOfRangeException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalArithmeticException : System.ArithmeticException
    {
        public LocalArithmeticException(string message, Exception inner) : base(message, inner) { }
        public LocalArithmeticException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreArithmeticException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalArithmeticException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalArithmeticException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalArithmeticException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalArrayTypeMismatchException : System.ArrayTypeMismatchException
    {
        public LocalArrayTypeMismatchException(string message, Exception inner) : base(message, inner) { }
        public LocalArrayTypeMismatchException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreArrayTypeMismatchException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalArrayTypeMismatchException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalArrayTypeMismatchException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalArrayTypeMismatchException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalBadImageFormatException : System.BadImageFormatException
    {
        public LocalBadImageFormatException(string message, Exception inner) : base(message, inner) { }
        public LocalBadImageFormatException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreBadImageFormatException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalBadImageFormatException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalBadImageFormatException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalBadImageFormatException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalCannotUnloadAppDomainException : System.CannotUnloadAppDomainException
    {
        public LocalCannotUnloadAppDomainException(string message, Exception inner) : base(message, inner) { }
        public LocalCannotUnloadAppDomainException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreCannotUnloadAppDomainException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalCannotUnloadAppDomainException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalCannotUnloadAppDomainException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalCannotUnloadAppDomainException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalInvalidAsynchronousStateException : System.ComponentModel.InvalidAsynchronousStateException
    {
        public LocalInvalidAsynchronousStateException(string message, Exception inner) : base(message, inner) { }
        public LocalInvalidAsynchronousStateException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidAsynchronousStateException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidAsynchronousStateException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalInvalidAsynchronousStateException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidAsynchronousStateException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalInvalidEnumArgumentException : System.ComponentModel.InvalidEnumArgumentException
    {
        public LocalInvalidEnumArgumentException(string message, Exception inner) : base(message, inner) { }
        public LocalInvalidEnumArgumentException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidEnumArgumentException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidEnumArgumentException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalInvalidEnumArgumentException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidEnumArgumentException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalWarningException : System.ComponentModel.WarningException
    {
        public LocalWarningException(string message, Exception inner) : base(message, inner) { }
        public LocalWarningException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreWarningException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalWarningException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalWarningException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalWarningException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalContextMarshalException : System.ContextMarshalException
    {
        public LocalContextMarshalException(string message, Exception inner) : base(message, inner) { }
        public LocalContextMarshalException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreContextMarshalException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalContextMarshalException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalContextMarshalException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalContextMarshalException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalDivideByZeroException : System.DivideByZeroException
    {
        public LocalDivideByZeroException(string message, Exception inner) : base(message, inner) { }
        public LocalDivideByZeroException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreDivideByZeroException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalDivideByZeroException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalDivideByZeroException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalDivideByZeroException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalDuplicateWaitObjectException : System.DuplicateWaitObjectException
    {
        public LocalDuplicateWaitObjectException(string message, Exception inner) : base(message, inner) { }
        public LocalDuplicateWaitObjectException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreDuplicateWaitObjectException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalDuplicateWaitObjectException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalDuplicateWaitObjectException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalDuplicateWaitObjectException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalEntryPointNotFoundException : System.EntryPointNotFoundException
    {
        public LocalEntryPointNotFoundException(string message, Exception inner) : base(message, inner) { }
        public LocalEntryPointNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreEntryPointNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalEntryPointNotFoundException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalEntryPointNotFoundException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalEntryPointNotFoundException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalException : System.Exception
    {
        public LocalException(string message, Exception inner) : base(message, inner) { }
        public LocalException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalFieldAccessException : System.FieldAccessException
    {
        public LocalFieldAccessException(string message, Exception inner) : base(message, inner) { }
        public LocalFieldAccessException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreFieldAccessException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalFieldAccessException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalFieldAccessException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalFieldAccessException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalFormatException : System.FormatException
    {
        public LocalFormatException(string message, Exception inner) : base(message, inner) { }
        public LocalFormatException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreFormatException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalFormatException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalFormatException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalFormatException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalInvalidCastException : System.InvalidCastException
    {
        public LocalInvalidCastException(string message, Exception inner) : base(message, inner) { }
        public LocalInvalidCastException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidCastException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidCastException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalInvalidCastException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidCastException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalInvalidOperationException : System.InvalidOperationException
    {
        public LocalInvalidOperationException(string message, Exception inner) : base(message, inner) { }
        public LocalInvalidOperationException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidOperationException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidOperationException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalInvalidOperationException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidOperationException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalInvalidTimeZoneException : System.InvalidTimeZoneException
    {
        public LocalInvalidTimeZoneException(string message, Exception inner) : base(message, inner) { }
        public LocalInvalidTimeZoneException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreInvalidTimeZoneException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalInvalidTimeZoneException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalInvalidTimeZoneException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalInvalidTimeZoneException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalMemberAccessException : System.MemberAccessException
    {
        public LocalMemberAccessException(string message, Exception inner) : base(message, inner) { }
        public LocalMemberAccessException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreMemberAccessException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMemberAccessException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalMemberAccessException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalMemberAccessException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalMethodAccessException : System.MethodAccessException
    {
        public LocalMethodAccessException(string message, Exception inner) : base(message, inner) { }
        public LocalMethodAccessException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreMethodAccessException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMethodAccessException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalMethodAccessException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalMethodAccessException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalMissingFieldException : System.MissingFieldException
    {
        public LocalMissingFieldException(string message, Exception inner) : base(message, inner) { }
        public LocalMissingFieldException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreMissingFieldException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMissingFieldException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalMissingFieldException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalMissingFieldException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalMissingMemberException : System.MissingMemberException
    {
        public LocalMissingMemberException(string message, Exception inner) : base(message, inner) { }
        public LocalMissingMemberException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreMissingMemberException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMissingMemberException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalMissingMemberException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalMissingMemberException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalMissingMethodException : System.MissingMethodException
    {
        public LocalMissingMethodException(string message, Exception inner) : base(message, inner) { }
        public LocalMissingMethodException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreMissingMethodException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalMissingMethodException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalMissingMethodException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalMissingMethodException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalNotFiniteNumberException : System.NotFiniteNumberException
    {
        public LocalNotFiniteNumberException(string message, Exception inner) : base(message, inner) { }
        public LocalNotFiniteNumberException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreNotFiniteNumberException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalNotFiniteNumberException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalNotFiniteNumberException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalNotFiniteNumberException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalNotImplementedException : System.NotImplementedException
    {
        public LocalNotImplementedException(string message, Exception inner) : base(message, inner) { }
        public LocalNotImplementedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreNotImplementedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalNotImplementedException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalNotImplementedException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalNotImplementedException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalNotSupportedException : System.NotSupportedException
    {
        public LocalNotSupportedException(string message, Exception inner) : base(message, inner) { }
        public LocalNotSupportedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreNotSupportedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalNotSupportedException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalNotSupportedException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalNotSupportedException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalNullReferenceException : System.NullReferenceException
    {
        public LocalNullReferenceException(string message, Exception inner) : base(message, inner) { }
        public LocalNullReferenceException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreNullReferenceException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalNullReferenceException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalNullReferenceException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalNullReferenceException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalObjectDisposedException : System.ObjectDisposedException
    {
        public LocalObjectDisposedException(string message, Exception inner) : base(message, inner) { }
        public LocalObjectDisposedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreObjectDisposedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalObjectDisposedException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalObjectDisposedException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalObjectDisposedException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalOperationCanceledException : System.OperationCanceledException
    {
        public LocalOperationCanceledException(string message, Exception inner) : base(message, inner) { }
        public LocalOperationCanceledException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreOperationCanceledException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalOperationCanceledException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalOperationCanceledException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalOperationCanceledException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalOutOfMemoryException : System.OutOfMemoryException
    {
        public LocalOutOfMemoryException(string message, Exception inner) : base(message, inner) { }
        public LocalOutOfMemoryException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreOutOfMemoryException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalOutOfMemoryException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalOutOfMemoryException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalOutOfMemoryException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalOverflowException : System.OverflowException
    {
        public LocalOverflowException(string message, Exception inner) : base(message, inner) { }
        public LocalOverflowException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreOverflowException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalOverflowException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalOverflowException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalOverflowException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalPlatformNotSupportedException : System.PlatformNotSupportedException
    {
        public LocalPlatformNotSupportedException(string message, Exception inner) : base(message, inner) { }
        public LocalPlatformNotSupportedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestorePlatformNotSupportedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalPlatformNotSupportedException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalPlatformNotSupportedException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalPlatformNotSupportedException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalRankException : System.RankException
    {
        public LocalRankException(string message, Exception inner) : base(message, inner) { }
        public LocalRankException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreRankException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalRankException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalRankException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalRankException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalSystemException : System.SystemException
    {
        public LocalSystemException(string message, Exception inner) : base(message, inner) { }
        public LocalSystemException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSystemException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalSystemException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalSystemException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalSystemException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalTimeZoneNotFoundException : System.TimeZoneNotFoundException
    {
        public LocalTimeZoneNotFoundException(string message, Exception inner) : base(message, inner) { }
        public LocalTimeZoneNotFoundException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTimeZoneNotFoundException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTimeZoneNotFoundException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalTimeZoneNotFoundException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTimeZoneNotFoundException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalTimeoutException : System.TimeoutException
    {
        public LocalTimeoutException(string message, Exception inner) : base(message, inner) { }
        public LocalTimeoutException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTimeoutException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTimeoutException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalTimeoutException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTimeoutException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalTypeAccessException : System.TypeAccessException
    {
        public LocalTypeAccessException(string message, Exception inner) : base(message, inner) { }
        public LocalTypeAccessException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTypeAccessException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTypeAccessException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalTypeAccessException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTypeAccessException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalTypeLoadException : System.TypeLoadException
    {
        public LocalTypeLoadException(string message, Exception inner) : base(message, inner) { }
        public LocalTypeLoadException(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int RestoreTypeLoadException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTypeLoadException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalTypeLoadException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.Save(info);
            return Compare(original, new LocalTypeLoadException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalTypeUnloadedException : System.TypeUnloadedException
    {
        public LocalTypeUnloadedException(string message, Exception inner) : base(message, inner) { }
        public LocalTypeUnloadedException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreTypeUnloadedException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalTypeUnloadedException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalTypeUnloadedException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalTypeUnloadedException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }

    private sealed class LocalUnauthorizedAccessException : System.UnauthorizedAccessException
    {
        public LocalUnauthorizedAccessException(string message, Exception inner) : base(message, inner) { }
        public LocalUnauthorizedAccessException(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreUnauthorizedAccessException(int x)
    {
        SerializationInfo info = null;
        if (x >= 0) info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        try
        {
            if (x <= 0) return new LocalUnauthorizedAccessException(info, default).HResult;
            var cause = new Exception("cause");
            var original = new LocalUnauthorizedAccessException("detail", cause);
            original.Source = "fixture";
            original.HelpLink = "help";
            original.GetObjectData(info, default);
            return Compare(original, new LocalUnauthorizedAccessException(info, default), info);
        }
        catch (ArgumentNullException error) { return x < 0 ? Hash(error.ParamName) : -10; }
        catch (SerializationException) { return x == 0 ? 11 : -11; }
    }
}
#pragma warning restore SYSLIB0050, SYSLIB0051
