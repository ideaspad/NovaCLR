#nullable disable

using System;
using System.ComponentModel;
using System.Runtime;
using System.Runtime.CompilerServices;

// Every constructor is a direct MemberRef. The dispatcher passes 0, 1, -1 and both Int32 limits.
// For ordinary exception types these select the default, message and message + cause constructors.
public static class ExceptionCases
{
    private static string Text(int x) => x == int.MaxValue ? "" : x < 0 ? "outer failure" : "detail";

    private static Exception Cause(int x) =>
        x < 0 ? new Exception(x == int.MinValue ? "first" : "second") : null;

    private static int Hash(string text)
    {
        int hash = 17;
        for (int i = 0; i < text.Length; i++)
            hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    private static int Observe(Exception caught, Exception cause)
    {
        if (caught.InnerException != cause) return -1;
        if (caught.GetBaseException() != (cause == null ? caught : cause)) return -2;
        int hash = Hash(caught.Message);
        if (cause != null) hash = unchecked(hash * 31 + Hash(caught.InnerException.Message));
        return unchecked(hash * 31 + caught.HResult);
    }

    public static int Rethrow(int x)
    {
        var root = new Exception(Text(x));
        var middle = new InvalidOperationException("middle", root);
        var original = new AmbiguousImplementationException("ambiguous", middle);
        try
        {
            try { throw original; }
            catch (AmbiguousImplementationException) { throw; }
        }
        catch (Exception caught)
        {
            if (caught != original || caught.InnerException != middle) return -3;
            if (caught.GetBaseException() != root || middle.InnerException != root) return -4;
            return unchecked(Hash(caught.Message) + 3 * Hash(middle.Message) + 5 * Hash(root.Message));
        }
    }

    public static int ThrowAmbiguousImplementation(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new AmbiguousImplementationException();
            if (x > 0) throw new AmbiguousImplementationException(Text(x));
            throw new AmbiguousImplementationException(Text(x), cause);
        }
        catch (AmbiguousImplementationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSwitchExpression(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new SwitchExpressionException();
            if (x > 0) throw new SwitchExpressionException(Text(x));
            throw new SwitchExpressionException(Text(x), cause);
        }
        catch (SwitchExpressionException caught) { return Observe(caught, cause); }
    }

    public static int ThrowAccessViolation(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new AccessViolationException();
            if (x > 0) throw new AccessViolationException(Text(x));
            throw new AccessViolationException(Text(x), cause);
        }
        catch (AccessViolationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowAggregate(int x)
    {
        try
        {
            if (x == 0) throw new AggregateException();
            throw new AggregateException(Text(x));
        }
        catch (AggregateException caught) { return Observe(caught, null); }
    }

    public static int ThrowAppDomainUnloaded(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new AppDomainUnloadedException();
            if (x > 0) throw new AppDomainUnloadedException(Text(x));
            throw new AppDomainUnloadedException(Text(x), cause);
        }
        catch (AppDomainUnloadedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowApplication(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new ApplicationException();
            if (x > 0) throw new ApplicationException(Text(x));
            throw new ApplicationException(Text(x), cause);
        }
        catch (ApplicationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowArgument(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new ArgumentException();
            if (x > 0) throw new ArgumentException(Text(x));
            throw new ArgumentException(Text(x), cause);
        }
        catch (ArgumentException caught) { return Observe(caught, cause); }
    }

    // The one-string overload does not take a message.
    public static int ThrowArgumentNull(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x >= 0) throw new ArgumentNullException();
            throw new ArgumentNullException(Text(x), cause);
        }
        catch (ArgumentNullException caught) { return Observe(caught, cause); }
    }

    // The one-string overload does not take a message.
    public static int ThrowArgumentOutOfRange(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x >= 0) throw new ArgumentOutOfRangeException();
            throw new ArgumentOutOfRangeException(Text(x), cause);
        }
        catch (ArgumentOutOfRangeException caught) { return Observe(caught, cause); }
    }

    public static int ThrowArithmetic(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new ArithmeticException();
            if (x > 0) throw new ArithmeticException(Text(x));
            throw new ArithmeticException(Text(x), cause);
        }
        catch (ArithmeticException caught) { return Observe(caught, cause); }
    }

    public static int ThrowArrayTypeMismatch(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new ArrayTypeMismatchException();
            if (x > 0) throw new ArrayTypeMismatchException(Text(x));
            throw new ArrayTypeMismatchException(Text(x), cause);
        }
        catch (ArrayTypeMismatchException caught) { return Observe(caught, cause); }
    }

    public static int ThrowBadImageFormat(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new BadImageFormatException();
            if (x > 0) throw new BadImageFormatException(Text(x));
            throw new BadImageFormatException(Text(x), cause);
        }
        catch (BadImageFormatException caught) { return Observe(caught, cause); }
    }

    public static int ThrowCannotUnloadAppDomain(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new CannotUnloadAppDomainException();
            if (x > 0) throw new CannotUnloadAppDomainException(Text(x));
            throw new CannotUnloadAppDomainException(Text(x), cause);
        }
        catch (CannotUnloadAppDomainException caught) { return Observe(caught, cause); }
    }

    public static int ThrowContextMarshal(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new ContextMarshalException();
            if (x > 0) throw new ContextMarshalException(Text(x));
            throw new ContextMarshalException(Text(x), cause);
        }
        catch (ContextMarshalException caught) { return Observe(caught, cause); }
    }

    public static int ThrowDivideByZero(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new DivideByZeroException();
            if (x > 0) throw new DivideByZeroException(Text(x));
            throw new DivideByZeroException(Text(x), cause);
        }
        catch (DivideByZeroException caught) { return Observe(caught, cause); }
    }

    // The one-string overload does not take a message.
    public static int ThrowDuplicateWaitObject(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x >= 0) throw new DuplicateWaitObjectException();
            throw new DuplicateWaitObjectException(Text(x), cause);
        }
        catch (DuplicateWaitObjectException caught) { return Observe(caught, cause); }
    }

    public static int ThrowEntryPointNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new EntryPointNotFoundException();
            if (x > 0) throw new EntryPointNotFoundException(Text(x));
            throw new EntryPointNotFoundException(Text(x), cause);
        }
        catch (EntryPointNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int Throw(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new Exception();
            if (x > 0) throw new Exception(Text(x));
            throw new Exception(Text(x), cause);
        }
        catch (Exception caught) { return Observe(caught, cause); }
    }

#pragma warning disable CS0618 // The obsolete public constructors remain in the .NET 10 reference assembly.
    public static int ThrowExecutionEngine(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new ExecutionEngineException();
            if (x > 0) throw new ExecutionEngineException(Text(x));
            throw new ExecutionEngineException(Text(x), cause);
        }
        catch (ExecutionEngineException caught) { return Observe(caught, cause); }
    }
#pragma warning restore CS0618

    public static int ThrowFieldAccess(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new FieldAccessException();
            if (x > 0) throw new FieldAccessException(Text(x));
            throw new FieldAccessException(Text(x), cause);
        }
        catch (FieldAccessException caught) { return Observe(caught, cause); }
    }

    public static int ThrowFormat(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new FormatException();
            if (x > 0) throw new FormatException(Text(x));
            throw new FormatException(Text(x), cause);
        }
        catch (FormatException caught) { return Observe(caught, cause); }
    }

    public static int ThrowIndexOutOfRange(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new IndexOutOfRangeException();
            if (x > 0) throw new IndexOutOfRangeException(Text(x));
            throw new IndexOutOfRangeException(Text(x), cause);
        }
        catch (IndexOutOfRangeException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInsufficientExecutionStack(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new InsufficientExecutionStackException();
            if (x > 0) throw new InsufficientExecutionStackException(Text(x));
            throw new InsufficientExecutionStackException(Text(x), cause);
        }
        catch (InsufficientExecutionStackException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInsufficientMemory(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new InsufficientMemoryException();
            if (x > 0) throw new InsufficientMemoryException(Text(x));
            throw new InsufficientMemoryException(Text(x), cause);
        }
        catch (InsufficientMemoryException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidCast(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new InvalidCastException();
            if (x > 0) throw new InvalidCastException(Text(x));
            throw new InvalidCastException(Text(x), cause);
        }
        catch (InvalidCastException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidOperation(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new InvalidOperationException();
            if (x > 0) throw new InvalidOperationException(Text(x));
            throw new InvalidOperationException(Text(x), cause);
        }
        catch (InvalidOperationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidProgram(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new InvalidProgramException();
            if (x > 0) throw new InvalidProgramException(Text(x));
            throw new InvalidProgramException(Text(x), cause);
        }
        catch (InvalidProgramException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidTimeZone(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new InvalidTimeZoneException();
            if (x > 0) throw new InvalidTimeZoneException(Text(x));
            throw new InvalidTimeZoneException(Text(x), cause);
        }
        catch (InvalidTimeZoneException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMemberAccess(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new MemberAccessException();
            if (x > 0) throw new MemberAccessException(Text(x));
            throw new MemberAccessException(Text(x), cause);
        }
        catch (MemberAccessException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMethodAccess(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new MethodAccessException();
            if (x > 0) throw new MethodAccessException(Text(x));
            throw new MethodAccessException(Text(x), cause);
        }
        catch (MethodAccessException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMissingField(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new MissingFieldException();
            if (x > 0) throw new MissingFieldException(Text(x));
            throw new MissingFieldException(Text(x), cause);
        }
        catch (MissingFieldException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMissingMember(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new MissingMemberException();
            if (x > 0) throw new MissingMemberException(Text(x));
            throw new MissingMemberException(Text(x), cause);
        }
        catch (MissingMemberException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMissingMethod(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new MissingMethodException();
            if (x > 0) throw new MissingMethodException(Text(x));
            throw new MissingMethodException(Text(x), cause);
        }
        catch (MissingMethodException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMulticastNotSupported(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new MulticastNotSupportedException();
            if (x > 0) throw new MulticastNotSupportedException(Text(x));
            throw new MulticastNotSupportedException(Text(x), cause);
        }
        catch (MulticastNotSupportedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowNotFiniteNumber(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new NotFiniteNumberException();
            if (x > 0) throw new NotFiniteNumberException(Text(x));
            throw new NotFiniteNumberException(Text(x), cause);
        }
        catch (NotFiniteNumberException caught) { return Observe(caught, cause); }
    }

    public static int ThrowNotImplemented(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new NotImplementedException();
            if (x > 0) throw new NotImplementedException(Text(x));
            throw new NotImplementedException(Text(x), cause);
        }
        catch (NotImplementedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowNotSupported(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new NotSupportedException();
            if (x > 0) throw new NotSupportedException(Text(x));
            throw new NotSupportedException(Text(x), cause);
        }
        catch (NotSupportedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowNullReference(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new NullReferenceException();
            if (x > 0) throw new NullReferenceException(Text(x));
            throw new NullReferenceException(Text(x), cause);
        }
        catch (NullReferenceException caught) { return Observe(caught, cause); }
    }

    // The one-string overload does not take a message.
    public static int ThrowObjectDisposed(int x)
    {
        Exception cause = Cause(x);
        try
        {
            throw new ObjectDisposedException(Text(x), cause);
        }
        catch (ObjectDisposedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowOperationCanceled(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new OperationCanceledException();
            if (x > 0) throw new OperationCanceledException(Text(x));
            throw new OperationCanceledException(Text(x), cause);
        }
        catch (OperationCanceledException caught) { return Observe(caught, cause); }
    }

    public static int ThrowOutOfMemory(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new OutOfMemoryException();
            if (x > 0) throw new OutOfMemoryException(Text(x));
            throw new OutOfMemoryException(Text(x), cause);
        }
        catch (OutOfMemoryException caught) { return Observe(caught, cause); }
    }

    public static int ThrowOverflow(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new OverflowException();
            if (x > 0) throw new OverflowException(Text(x));
            throw new OverflowException(Text(x), cause);
        }
        catch (OverflowException caught) { return Observe(caught, cause); }
    }

    public static int ThrowPlatformNotSupported(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new PlatformNotSupportedException();
            if (x > 0) throw new PlatformNotSupportedException(Text(x));
            throw new PlatformNotSupportedException(Text(x), cause);
        }
        catch (PlatformNotSupportedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowRank(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new RankException();
            if (x > 0) throw new RankException(Text(x));
            throw new RankException(Text(x), cause);
        }
        catch (RankException caught) { return Observe(caught, cause); }
    }

    public static int ThrowStackOverflow(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new StackOverflowException();
            if (x > 0) throw new StackOverflowException(Text(x));
            throw new StackOverflowException(Text(x), cause);
        }
        catch (StackOverflowException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSystem(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new SystemException();
            if (x > 0) throw new SystemException(Text(x));
            throw new SystemException(Text(x), cause);
        }
        catch (SystemException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTimeout(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new TimeoutException();
            if (x > 0) throw new TimeoutException(Text(x));
            throw new TimeoutException(Text(x), cause);
        }
        catch (TimeoutException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTimeZoneNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new TimeZoneNotFoundException();
            if (x > 0) throw new TimeZoneNotFoundException(Text(x));
            throw new TimeZoneNotFoundException(Text(x), cause);
        }
        catch (TimeZoneNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTypeAccess(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new TypeAccessException();
            if (x > 0) throw new TypeAccessException(Text(x));
            throw new TypeAccessException(Text(x), cause);
        }
        catch (TypeAccessException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTypeLoad(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new TypeLoadException();
            if (x > 0) throw new TypeLoadException(Text(x));
            throw new TypeLoadException(Text(x), cause);
        }
        catch (TypeLoadException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTypeUnloaded(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new TypeUnloadedException();
            if (x > 0) throw new TypeUnloadedException(Text(x));
            throw new TypeUnloadedException(Text(x), cause);
        }
        catch (TypeUnloadedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowUnauthorizedAccess(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new UnauthorizedAccessException();
            if (x > 0) throw new UnauthorizedAccessException(Text(x));
            throw new UnauthorizedAccessException(Text(x), cause);
        }
        catch (UnauthorizedAccessException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidAsynchronousState(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new InvalidAsynchronousStateException();
            if (x > 0) throw new InvalidAsynchronousStateException(Text(x));
            throw new InvalidAsynchronousStateException(Text(x), cause);
        }
        catch (InvalidAsynchronousStateException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidEnumArgument(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new InvalidEnumArgumentException();
            if (x > 0) throw new InvalidEnumArgumentException(Text(x));
            throw new InvalidEnumArgumentException(Text(x), cause);
        }
        catch (InvalidEnumArgumentException caught) { return Observe(caught, cause); }
    }

    public static int ThrowWarning(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new WarningException();
            if (x > 0) throw new WarningException(Text(x));
            throw new WarningException(Text(x), cause);
        }
        catch (WarningException caught) { return Observe(caught, cause); }
    }

    public static int ThrowKeyNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Collections.Generic.KeyNotFoundException();
            if (x > 0) throw new System.Collections.Generic.KeyNotFoundException(Text(x));
            throw new System.Collections.Generic.KeyNotFoundException(Text(x), cause);
        }
        catch (System.Collections.Generic.KeyNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int ThrowUnreachable(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Diagnostics.UnreachableException();
            if (x > 0) throw new System.Diagnostics.UnreachableException(Text(x));
            throw new System.Diagnostics.UnreachableException(Text(x), cause);
        }
        catch (System.Diagnostics.UnreachableException caught) { return Observe(caught, cause); }
    }

    public static int ThrowCultureNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Globalization.CultureNotFoundException();
            if (x > 0) throw new System.Globalization.CultureNotFoundException(Text(x));
            throw new System.Globalization.CultureNotFoundException(Text(x), cause);
        }
        catch (System.Globalization.CultureNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int ThrowDirectoryNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.DirectoryNotFoundException();
            if (x > 0) throw new System.IO.DirectoryNotFoundException(Text(x));
            throw new System.IO.DirectoryNotFoundException(Text(x), cause);
        }
        catch (System.IO.DirectoryNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int ThrowEndOfStream(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.EndOfStreamException();
            if (x > 0) throw new System.IO.EndOfStreamException(Text(x));
            throw new System.IO.EndOfStreamException(Text(x), cause);
        }
        catch (System.IO.EndOfStreamException caught) { return Observe(caught, cause); }
    }

    public static int ThrowFileLoad(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.FileLoadException();
            if (x > 0) throw new System.IO.FileLoadException(Text(x));
            throw new System.IO.FileLoadException(Text(x), cause);
        }
        catch (System.IO.FileLoadException caught) { return Observe(caught, cause); }
    }

    public static int ThrowFileNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.FileNotFoundException();
            if (x > 0) throw new System.IO.FileNotFoundException(Text(x));
            throw new System.IO.FileNotFoundException(Text(x), cause);
        }
        catch (System.IO.FileNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int ThrowIO(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.IOException();
            if (x > 0) throw new System.IO.IOException(Text(x));
            throw new System.IO.IOException(Text(x), cause);
        }
        catch (System.IO.IOException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidData(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.InvalidDataException();
            if (x > 0) throw new System.IO.InvalidDataException(Text(x));
            throw new System.IO.InvalidDataException(Text(x), cause);
        }
        catch (System.IO.InvalidDataException caught) { return Observe(caught, cause); }
    }

    public static int ThrowPathTooLong(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.PathTooLongException();
            if (x > 0) throw new System.IO.PathTooLongException(Text(x));
            throw new System.IO.PathTooLongException(Text(x), cause);
        }
        catch (System.IO.PathTooLongException caught) { return Observe(caught, cause); }
    }

    public static int ThrowAmbiguousMatch(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Reflection.AmbiguousMatchException();
            if (x > 0) throw new System.Reflection.AmbiguousMatchException(Text(x));
            throw new System.Reflection.AmbiguousMatchException(Text(x), cause);
        }
        catch (System.Reflection.AmbiguousMatchException caught) { return Observe(caught, cause); }
    }

    public static int ThrowCustomAttributeFormat(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Reflection.CustomAttributeFormatException();
            if (x > 0) throw new System.Reflection.CustomAttributeFormatException(Text(x));
            throw new System.Reflection.CustomAttributeFormatException(Text(x), cause);
        }
        catch (System.Reflection.CustomAttributeFormatException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidFilterCriteria(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Reflection.InvalidFilterCriteriaException();
            if (x > 0) throw new System.Reflection.InvalidFilterCriteriaException(Text(x));
            throw new System.Reflection.InvalidFilterCriteriaException(Text(x), cause);
        }
        catch (System.Reflection.InvalidFilterCriteriaException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTarget(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Reflection.TargetException();
            if (x > 0) throw new System.Reflection.TargetException(Text(x));
            throw new System.Reflection.TargetException(Text(x), cause);
        }
        catch (System.Reflection.TargetException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTargetInvocation(int x)
    {
        Exception cause = Cause(x);
        try
        {
            throw new System.Reflection.TargetInvocationException(Text(x), cause);
        }
        catch (System.Reflection.TargetInvocationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTargetParameterCount(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Reflection.TargetParameterCountException();
            if (x > 0) throw new System.Reflection.TargetParameterCountException(Text(x));
            throw new System.Reflection.TargetParameterCountException(Text(x), cause);
        }
        catch (System.Reflection.TargetParameterCountException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMissingManifestResource(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Resources.MissingManifestResourceException();
            if (x > 0) throw new System.Resources.MissingManifestResourceException(Text(x));
            throw new System.Resources.MissingManifestResourceException(Text(x), cause);
        }
        catch (System.Resources.MissingManifestResourceException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMissingSatelliteAssembly(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Resources.MissingSatelliteAssemblyException();
            if (x > 0) throw new System.Resources.MissingSatelliteAssemblyException(Text(x));
            throw new System.Resources.MissingSatelliteAssemblyException(Text(x), cause);
        }
        catch (System.Resources.MissingSatelliteAssemblyException caught) { return Observe(caught, cause); }
    }

    public static int ThrowExternal(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.InteropServices.ExternalException();
            if (x > 0) throw new System.Runtime.InteropServices.ExternalException(Text(x));
            throw new System.Runtime.InteropServices.ExternalException(Text(x), cause);
        }
        catch (System.Runtime.InteropServices.ExternalException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSerialization(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.Serialization.SerializationException();
            if (x > 0) throw new System.Runtime.Serialization.SerializationException(Text(x));
            throw new System.Runtime.Serialization.SerializationException(Text(x), cause);
        }
        catch (System.Runtime.Serialization.SerializationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowCryptographic(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Security.Cryptography.CryptographicException();
            if (x > 0) throw new System.Security.Cryptography.CryptographicException(Text(x));
            throw new System.Security.Cryptography.CryptographicException(Text(x), cause);
        }
        catch (System.Security.Cryptography.CryptographicException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSecurity(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Security.SecurityException();
            if (x > 0) throw new System.Security.SecurityException(Text(x));
            throw new System.Security.SecurityException(Text(x), cause);
        }
        catch (System.Security.SecurityException caught) { return Observe(caught, cause); }
    }

    public static int ThrowVerification(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Security.VerificationException();
            if (x > 0) throw new System.Security.VerificationException(Text(x));
            throw new System.Security.VerificationException(Text(x), cause);
        }
        catch (System.Security.VerificationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowDecoderFallback(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Text.DecoderFallbackException();
            if (x > 0) throw new System.Text.DecoderFallbackException(Text(x));
            throw new System.Text.DecoderFallbackException(Text(x), cause);
        }
        catch (System.Text.DecoderFallbackException caught) { return Observe(caught, cause); }
    }

    public static int ThrowEncoderFallback(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Text.EncoderFallbackException();
            if (x > 0) throw new System.Text.EncoderFallbackException(Text(x));
            throw new System.Text.EncoderFallbackException(Text(x), cause);
        }
        catch (System.Text.EncoderFallbackException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTaskCanceled(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.Tasks.TaskCanceledException();
            if (x > 0) throw new System.Threading.Tasks.TaskCanceledException(Text(x));
            throw new System.Threading.Tasks.TaskCanceledException(Text(x), cause);
        }
        catch (System.Threading.Tasks.TaskCanceledException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTaskScheduler(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.Tasks.TaskSchedulerException();
            if (x > 0) throw new System.Threading.Tasks.TaskSchedulerException(Text(x));
            throw new System.Threading.Tasks.TaskSchedulerException(Text(x), cause);
        }
        catch (System.Threading.Tasks.TaskSchedulerException caught) { return Observe(caught, cause); }
    }

    public static int ThrowUriFormat(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new UriFormatException();
            if (x > 0) throw new UriFormatException(Text(x));
            throw new UriFormatException(Text(x), cause);
        }
        catch (UriFormatException caught) { return Observe(caught, cause); }
    }

    // A null message, an empty message and a missing argument have different semantics.
    public static int NullMessage(int x)
    {
        Exception cause = Cause(x);
        if (x == 0) return Observe(new System.IO.IOException((string)null), null);
        if (x == 1) return Observe(new SystemException(null), null);
        if (x == -1) return Observe(new ApplicationException(null, cause), cause);
        if (x == int.MinValue) return Observe(new ContextMarshalException(null, cause), cause);
        return Observe(new System.IO.IOException(""), null);
    }

    private static void Propagate(Exception error)
    {
        try { throw error; }
        catch (System.IO.IOException) { throw; }
    }

    public static int RethrowWithCause(int x)
    {
        Exception cause = Cause(x);
        var error = new System.IO.EndOfStreamException(Text(x), cause);
        try { Propagate(error); }
        catch (System.IO.FileNotFoundException) { return -3; }
        catch (System.IO.IOException caught)
        {
            if (caught != error) return -4;
            return Observe(caught, cause);
        }
        return -5;
    }
}
