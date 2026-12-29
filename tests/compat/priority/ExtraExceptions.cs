#nullable disable

using System;

// The five inputs exercise an omitted argument, an explicit message, an empty message,
// and two distinct inner exceptions. The inner HRESULT differs from System.Exception.
public static class ExtraExceptionCases
{
    private static string Text(int x) => x == int.MaxValue ? "" : x < 0 ? "失败" : "detail";
    private static Exception Cause(int x) =>
        x < 0 ? new InvalidOperationException(x == int.MinValue ? "first" : "second") : null;

    private static int Observe(Exception caught, Exception cause)
    {
        if (caught.InnerException != cause) return -1;
        if (caught.GetBaseException() != (cause == null ? caught : cause)) return -2;
        string text = caught.Message;
        int hash = caught.HResult;
        for (int i = 0; i < text.Length; i++) hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    public static int ThrowValidation(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.ComponentModel.DataAnnotations.ValidationException();
            if (x < 0) throw new System.ComponentModel.DataAnnotations.ValidationException(Text(x), cause);
            throw new System.ComponentModel.DataAnnotations.ValidationException(Text(x));
        }
        catch (System.ComponentModel.DataAnnotations.ValidationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowCheckout(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.ComponentModel.Design.CheckoutException();
            if (x < 0) throw new System.ComponentModel.Design.CheckoutException(Text(x), cause);
            throw new System.ComponentModel.Design.CheckoutException(Text(x));
        }
        catch (System.ComponentModel.Design.CheckoutException caught) { return Observe(caught, cause); }
    }

    public static int ThrowConstraint(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.ConstraintException();
            if (x < 0) throw new System.Data.ConstraintException(Text(x), cause);
            throw new System.Data.ConstraintException(Text(x));
        }
        catch (System.Data.ConstraintException caught) { return Observe(caught, cause); }
    }

    public static int ThrowDBConcurrency(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.DBConcurrencyException();
            if (x < 0) throw new System.Data.DBConcurrencyException(Text(x), cause);
            throw new System.Data.DBConcurrencyException(Text(x));
        }
        catch (System.Data.DBConcurrencyException caught) { return Observe(caught, cause); }
    }

    public static int ThrowData(int x)
    {
        try
        {
            if (x == 0) throw new System.Data.DataException();
            throw new System.Data.DataException(Text(x));
        }
        catch (System.Data.DataException caught) { return Observe(caught, null); }
    }

    public static int ThrowDeletedRowInaccessible(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.DeletedRowInaccessibleException();
            if (x < 0) throw new System.Data.DeletedRowInaccessibleException(Text(x), cause);
            throw new System.Data.DeletedRowInaccessibleException(Text(x));
        }
        catch (System.Data.DeletedRowInaccessibleException caught) { return Observe(caught, cause); }
    }

    public static int ThrowDuplicateName(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.DuplicateNameException();
            if (x < 0) throw new System.Data.DuplicateNameException(Text(x), cause);
            throw new System.Data.DuplicateNameException(Text(x));
        }
        catch (System.Data.DuplicateNameException caught) { return Observe(caught, cause); }
    }

    public static int ThrowEvaluate(int x)
    {
        try
        {
            if (x == 0) throw new System.Data.EvaluateException();
            throw new System.Data.EvaluateException(Text(x));
        }
        catch (System.Data.EvaluateException caught) { return Observe(caught, null); }
    }

    public static int ThrowInRowChangingEvent(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.InRowChangingEventException();
            if (x < 0) throw new System.Data.InRowChangingEventException(Text(x), cause);
            throw new System.Data.InRowChangingEventException(Text(x));
        }
        catch (System.Data.InRowChangingEventException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidConstraint(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.InvalidConstraintException();
            if (x < 0) throw new System.Data.InvalidConstraintException(Text(x), cause);
            throw new System.Data.InvalidConstraintException(Text(x));
        }
        catch (System.Data.InvalidConstraintException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidExpression(int x)
    {
        try
        {
            if (x == 0) throw new System.Data.InvalidExpressionException();
            throw new System.Data.InvalidExpressionException(Text(x));
        }
        catch (System.Data.InvalidExpressionException caught) { return Observe(caught, null); }
    }

    public static int ThrowMissingPrimaryKey(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.MissingPrimaryKeyException();
            if (x < 0) throw new System.Data.MissingPrimaryKeyException(Text(x), cause);
            throw new System.Data.MissingPrimaryKeyException(Text(x));
        }
        catch (System.Data.MissingPrimaryKeyException caught) { return Observe(caught, cause); }
    }

    public static int ThrowNoNullAllowed(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.NoNullAllowedException();
            if (x < 0) throw new System.Data.NoNullAllowedException(Text(x), cause);
            throw new System.Data.NoNullAllowedException(Text(x));
        }
        catch (System.Data.NoNullAllowedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowReadOnly(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.ReadOnlyException();
            if (x < 0) throw new System.Data.ReadOnlyException(Text(x), cause);
            throw new System.Data.ReadOnlyException(Text(x));
        }
        catch (System.Data.ReadOnlyException caught) { return Observe(caught, cause); }
    }

    public static int ThrowRowNotInTable(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.RowNotInTableException();
            if (x < 0) throw new System.Data.RowNotInTableException(Text(x), cause);
            throw new System.Data.RowNotInTableException(Text(x));
        }
        catch (System.Data.RowNotInTableException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSqlAlreadyFilled(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.SqlTypes.SqlAlreadyFilledException();
            if (x < 0) throw new System.Data.SqlTypes.SqlAlreadyFilledException(Text(x), cause);
            throw new System.Data.SqlTypes.SqlAlreadyFilledException(Text(x));
        }
        catch (System.Data.SqlTypes.SqlAlreadyFilledException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSqlNotFilled(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.SqlTypes.SqlNotFilledException();
            if (x < 0) throw new System.Data.SqlTypes.SqlNotFilledException(Text(x), cause);
            throw new System.Data.SqlTypes.SqlNotFilledException(Text(x));
        }
        catch (System.Data.SqlTypes.SqlNotFilledException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSqlNullValue(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.SqlTypes.SqlNullValueException();
            if (x < 0) throw new System.Data.SqlTypes.SqlNullValueException(Text(x), cause);
            throw new System.Data.SqlTypes.SqlNullValueException(Text(x));
        }
        catch (System.Data.SqlTypes.SqlNullValueException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSqlTruncate(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.SqlTypes.SqlTruncateException();
            if (x < 0) throw new System.Data.SqlTypes.SqlTruncateException(Text(x), cause);
            throw new System.Data.SqlTypes.SqlTruncateException(Text(x));
        }
        catch (System.Data.SqlTypes.SqlTruncateException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSqlType(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.SqlTypes.SqlTypeException();
            if (x < 0) throw new System.Data.SqlTypes.SqlTypeException(Text(x), cause);
            throw new System.Data.SqlTypes.SqlTypeException(Text(x));
        }
        catch (System.Data.SqlTypes.SqlTypeException caught) { return Observe(caught, cause); }
    }

    public static int ThrowStrongTyping(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.StrongTypingException();
            if (x < 0) throw new System.Data.StrongTypingException(Text(x), cause);
            throw new System.Data.StrongTypingException(Text(x));
        }
        catch (System.Data.StrongTypingException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSyntaxError(int x)
    {
        try
        {
            if (x == 0) throw new System.Data.SyntaxErrorException();
            throw new System.Data.SyntaxErrorException(Text(x));
        }
        catch (System.Data.SyntaxErrorException caught) { return Observe(caught, null); }
    }

    public static int ThrowVersionNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Data.VersionNotFoundException();
            if (x < 0) throw new System.Data.VersionNotFoundException(Text(x), cause);
            throw new System.Data.VersionNotFoundException(Text(x));
        }
        catch (System.Data.VersionNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int ThrowDataMisaligned(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.DataMisalignedException();
            if (x < 0) throw new System.DataMisalignedException(Text(x), cause);
            throw new System.DataMisalignedException(Text(x));
        }
        catch (System.DataMisalignedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowEventSource(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Diagnostics.Tracing.EventSourceException();
            if (x < 0) throw new System.Diagnostics.Tracing.EventSourceException(Text(x), cause);
            throw new System.Diagnostics.Tracing.EventSourceException(Text(x));
        }
        catch (System.Diagnostics.Tracing.EventSourceException caught) { return Observe(caught, cause); }
    }

    public static int ThrowDllNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.DllNotFoundException();
            if (x < 0) throw new System.DllNotFoundException(Text(x), cause);
            throw new System.DllNotFoundException(Text(x));
        }
        catch (System.DllNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int ThrowAsnContent(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Formats.Asn1.AsnContentException();
            if (x < 0) throw new System.Formats.Asn1.AsnContentException(Text(x), cause);
            throw new System.Formats.Asn1.AsnContentException(Text(x));
        }
        catch (System.Formats.Asn1.AsnContentException caught) { return Observe(caught, cause); }
    }

    public static int ThrowDriveNotFound(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.DriveNotFoundException();
            if (x < 0) throw new System.IO.DriveNotFoundException(Text(x), cause);
            throw new System.IO.DriveNotFoundException(Text(x));
        }
        catch (System.IO.DriveNotFoundException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInternalBufferOverflow(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.InternalBufferOverflowException();
            if (x < 0) throw new System.IO.InternalBufferOverflowException(Text(x), cause);
            throw new System.IO.InternalBufferOverflowException(Text(x));
        }
        catch (System.IO.InternalBufferOverflowException caught) { return Observe(caught, cause); }
    }

    public static int ThrowIsolatedStorage(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.IO.IsolatedStorage.IsolatedStorageException();
            if (x < 0) throw new System.IO.IsolatedStorage.IsolatedStorageException(Text(x), cause);
            throw new System.IO.IsolatedStorage.IsolatedStorageException(Text(x));
        }
        catch (System.IO.IsolatedStorage.IsolatedStorageException caught) { return Observe(caught, cause); }
    }

    public static int ThrowCookie(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Net.CookieException();
            if (x < 0) throw new System.Net.CookieException(Text(x), cause);
            throw new System.Net.CookieException(Text(x));
        }
        catch (System.Net.CookieException caught) { return Observe(caught, cause); }
    }

    public static int ThrowHttpRequest(int x)
    {
        try
        {
            if (x == 0) throw new System.Net.Http.HttpRequestException();
            throw new System.Net.Http.HttpRequestException(Text(x));
        }
        catch (System.Net.Http.HttpRequestException caught) { return Observe(caught, null); }
    }

    public static int ThrowSmtp(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Net.Mail.SmtpException();
            if (x < 0) throw new System.Net.Mail.SmtpException(Text(x), cause);
            throw new System.Net.Mail.SmtpException(Text(x));
        }
        catch (System.Net.Mail.SmtpException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSmtpFailedRecipient(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Net.Mail.SmtpFailedRecipientException();
            if (x < 0) throw new System.Net.Mail.SmtpFailedRecipientException(Text(x), cause);
            throw new System.Net.Mail.SmtpFailedRecipientException(Text(x));
        }
        catch (System.Net.Mail.SmtpFailedRecipientException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSmtpFailedRecipients(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Net.Mail.SmtpFailedRecipientsException();
            if (x < 0) throw new System.Net.Mail.SmtpFailedRecipientsException(Text(x), cause);
            throw new System.Net.Mail.SmtpFailedRecipientsException(Text(x));
        }
        catch (System.Net.Mail.SmtpFailedRecipientsException caught) { return Observe(caught, cause); }
    }

    public static int ThrowPing(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x < 0) throw new System.Net.NetworkInformation.PingException(Text(x), cause);
            throw new System.Net.NetworkInformation.PingException(Text(x));
        }
        catch (System.Net.NetworkInformation.PingException caught) { return Observe(caught, cause); }
    }

    public static int ThrowProtocolViolation(int x)
    {
        try
        {
            if (x == 0) throw new System.Net.ProtocolViolationException();
            throw new System.Net.ProtocolViolationException(Text(x));
        }
        catch (System.Net.ProtocolViolationException caught) { return Observe(caught, null); }
    }

    public static int ThrowWeb(int x)
    {
        try
        {
            if (x == 0) throw new System.Net.WebException();
            throw new System.Net.WebException(Text(x));
        }
        catch (System.Net.WebException caught) { return Observe(caught, null); }
    }

    public static int ThrowImageFormatLimitation(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Reflection.Metadata.ImageFormatLimitationException();
            if (x < 0) throw new System.Reflection.Metadata.ImageFormatLimitationException(Text(x), cause);
            throw new System.Reflection.Metadata.ImageFormatLimitationException(Text(x));
        }
        catch (System.Reflection.Metadata.ImageFormatLimitationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowCOM(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.InteropServices.COMException();
            if (x < 0) throw new System.Runtime.InteropServices.COMException(Text(x), cause);
            throw new System.Runtime.InteropServices.COMException(Text(x));
        }
        catch (System.Runtime.InteropServices.COMException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidComObject(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.InteropServices.InvalidComObjectException();
            if (x < 0) throw new System.Runtime.InteropServices.InvalidComObjectException(Text(x), cause);
            throw new System.Runtime.InteropServices.InvalidComObjectException(Text(x));
        }
        catch (System.Runtime.InteropServices.InvalidComObjectException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidOleVariantType(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.InteropServices.InvalidOleVariantTypeException();
            if (x < 0) throw new System.Runtime.InteropServices.InvalidOleVariantTypeException(Text(x), cause);
            throw new System.Runtime.InteropServices.InvalidOleVariantTypeException(Text(x));
        }
        catch (System.Runtime.InteropServices.InvalidOleVariantTypeException caught) { return Observe(caught, cause); }
    }

    public static int ThrowMarshalDirective(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.InteropServices.MarshalDirectiveException();
            if (x < 0) throw new System.Runtime.InteropServices.MarshalDirectiveException(Text(x), cause);
            throw new System.Runtime.InteropServices.MarshalDirectiveException(Text(x));
        }
        catch (System.Runtime.InteropServices.MarshalDirectiveException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSEH(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.InteropServices.SEHException();
            if (x < 0) throw new System.Runtime.InteropServices.SEHException(Text(x), cause);
            throw new System.Runtime.InteropServices.SEHException(Text(x));
        }
        catch (System.Runtime.InteropServices.SEHException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSafeArrayRankMismatch(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.InteropServices.SafeArrayRankMismatchException();
            if (x < 0) throw new System.Runtime.InteropServices.SafeArrayRankMismatchException(Text(x), cause);
            throw new System.Runtime.InteropServices.SafeArrayRankMismatchException(Text(x));
        }
        catch (System.Runtime.InteropServices.SafeArrayRankMismatchException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSafeArrayTypeMismatch(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.InteropServices.SafeArrayTypeMismatchException();
            if (x < 0) throw new System.Runtime.InteropServices.SafeArrayTypeMismatchException(Text(x), cause);
            throw new System.Runtime.InteropServices.SafeArrayTypeMismatchException(Text(x));
        }
        catch (System.Runtime.InteropServices.SafeArrayTypeMismatchException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidDataContract(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Runtime.Serialization.InvalidDataContractException();
            if (x < 0) throw new System.Runtime.Serialization.InvalidDataContractException(Text(x), cause);
            throw new System.Runtime.Serialization.InvalidDataContractException(Text(x));
        }
        catch (System.Runtime.Serialization.InvalidDataContractException caught) { return Observe(caught, cause); }
    }

    public static int ThrowAuthentication(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Security.Authentication.AuthenticationException();
            if (x < 0) throw new System.Security.Authentication.AuthenticationException(Text(x), cause);
            throw new System.Security.Authentication.AuthenticationException(Text(x));
        }
        catch (System.Security.Authentication.AuthenticationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowInvalidCredential(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Security.Authentication.InvalidCredentialException();
            if (x < 0) throw new System.Security.Authentication.InvalidCredentialException(Text(x), cause);
            throw new System.Security.Authentication.InvalidCredentialException(Text(x));
        }
        catch (System.Security.Authentication.InvalidCredentialException caught) { return Observe(caught, cause); }
    }

    public static int ThrowAuthenticationTagMismatch(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Security.Cryptography.AuthenticationTagMismatchException();
            if (x < 0) throw new System.Security.Cryptography.AuthenticationTagMismatchException(Text(x), cause);
            throw new System.Security.Cryptography.AuthenticationTagMismatchException(Text(x));
        }
        catch (System.Security.Cryptography.AuthenticationTagMismatchException caught) { return Observe(caught, cause); }
    }

    public static int ThrowCryptographicUnexpectedOperation(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Security.Cryptography.CryptographicUnexpectedOperationException();
            if (x < 0) throw new System.Security.Cryptography.CryptographicUnexpectedOperationException(Text(x), cause);
            throw new System.Security.Cryptography.CryptographicUnexpectedOperationException(Text(x));
        }
        catch (System.Security.Cryptography.CryptographicUnexpectedOperationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowJson(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Text.Json.JsonException();
            if (x < 0) throw new System.Text.Json.JsonException(Text(x), cause);
            throw new System.Text.Json.JsonException(Text(x));
        }
        catch (System.Text.Json.JsonException caught) { return Observe(caught, cause); }
    }

    public static int ThrowRegexMatchTimeout(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Text.RegularExpressions.RegexMatchTimeoutException();
            if (x < 0) throw new System.Text.RegularExpressions.RegexMatchTimeoutException(Text(x), cause);
            throw new System.Text.RegularExpressions.RegexMatchTimeoutException(Text(x));
        }
        catch (System.Text.RegularExpressions.RegexMatchTimeoutException caught) { return Observe(caught, cause); }
    }

    public static int ThrowAbandonedMutex(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.AbandonedMutexException();
            if (x < 0) throw new System.Threading.AbandonedMutexException(Text(x), cause);
            throw new System.Threading.AbandonedMutexException(Text(x));
        }
        catch (System.Threading.AbandonedMutexException caught) { return Observe(caught, cause); }
    }

    public static int ThrowBarrierPostPhase(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.BarrierPostPhaseException();
            if (x < 0) throw new System.Threading.BarrierPostPhaseException(Text(x), cause);
            throw new System.Threading.BarrierPostPhaseException(Text(x));
        }
        catch (System.Threading.BarrierPostPhaseException caught) { return Observe(caught, cause); }
    }

    public static int ThrowChannelClosed(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.Channels.ChannelClosedException();
            if (x < 0) throw new System.Threading.Channels.ChannelClosedException(Text(x), cause);
            throw new System.Threading.Channels.ChannelClosedException(Text(x));
        }
        catch (System.Threading.Channels.ChannelClosedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowLockRecursion(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.LockRecursionException();
            if (x < 0) throw new System.Threading.LockRecursionException(Text(x), cause);
            throw new System.Threading.LockRecursionException(Text(x));
        }
        catch (System.Threading.LockRecursionException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSemaphoreFull(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.SemaphoreFullException();
            if (x < 0) throw new System.Threading.SemaphoreFullException(Text(x), cause);
            throw new System.Threading.SemaphoreFullException(Text(x));
        }
        catch (System.Threading.SemaphoreFullException caught) { return Observe(caught, cause); }
    }

    public static int ThrowSynchronizationLock(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.SynchronizationLockException();
            if (x < 0) throw new System.Threading.SynchronizationLockException(Text(x), cause);
            throw new System.Threading.SynchronizationLockException(Text(x));
        }
        catch (System.Threading.SynchronizationLockException caught) { return Observe(caught, cause); }
    }

    public static int ThrowThreadInterrupted(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.ThreadInterruptedException();
            if (x < 0) throw new System.Threading.ThreadInterruptedException(Text(x), cause);
            throw new System.Threading.ThreadInterruptedException(Text(x));
        }
        catch (System.Threading.ThreadInterruptedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowThreadState(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.ThreadStateException();
            if (x < 0) throw new System.Threading.ThreadStateException(Text(x), cause);
            throw new System.Threading.ThreadStateException(Text(x));
        }
        catch (System.Threading.ThreadStateException caught) { return Observe(caught, cause); }
    }

    public static int ThrowWaitHandleCannotBeOpened(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Threading.WaitHandleCannotBeOpenedException();
            if (x < 0) throw new System.Threading.WaitHandleCannotBeOpenedException(Text(x), cause);
            throw new System.Threading.WaitHandleCannotBeOpenedException(Text(x));
        }
        catch (System.Threading.WaitHandleCannotBeOpenedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTransactionAborted(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Transactions.TransactionAbortedException();
            if (x < 0) throw new System.Transactions.TransactionAbortedException(Text(x), cause);
            throw new System.Transactions.TransactionAbortedException(Text(x));
        }
        catch (System.Transactions.TransactionAbortedException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTransaction(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Transactions.TransactionException();
            if (x < 0) throw new System.Transactions.TransactionException(Text(x), cause);
            throw new System.Transactions.TransactionException(Text(x));
        }
        catch (System.Transactions.TransactionException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTransactionInDoubt(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Transactions.TransactionInDoubtException();
            if (x < 0) throw new System.Transactions.TransactionInDoubtException(Text(x), cause);
            throw new System.Transactions.TransactionInDoubtException(Text(x));
        }
        catch (System.Transactions.TransactionInDoubtException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTransactionManagerCommunication(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Transactions.TransactionManagerCommunicationException();
            if (x < 0) throw new System.Transactions.TransactionManagerCommunicationException(Text(x), cause);
            throw new System.Transactions.TransactionManagerCommunicationException(Text(x));
        }
        catch (System.Transactions.TransactionManagerCommunicationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowTransactionPromotion(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Transactions.TransactionPromotionException();
            if (x < 0) throw new System.Transactions.TransactionPromotionException(Text(x), cause);
            throw new System.Transactions.TransactionPromotionException(Text(x));
        }
        catch (System.Transactions.TransactionPromotionException caught) { return Observe(caught, cause); }
    }

    public static int ThrowXmlSchema(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Xml.Schema.XmlSchemaException();
            if (x < 0) throw new System.Xml.Schema.XmlSchemaException(Text(x), cause);
            throw new System.Xml.Schema.XmlSchemaException(Text(x));
        }
        catch (System.Xml.Schema.XmlSchemaException caught) { return Observe(caught, cause); }
    }

    public static int ThrowXmlSchemaInference(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Xml.Schema.XmlSchemaInferenceException();
            if (x < 0) throw new System.Xml.Schema.XmlSchemaInferenceException(Text(x), cause);
            throw new System.Xml.Schema.XmlSchemaInferenceException(Text(x));
        }
        catch (System.Xml.Schema.XmlSchemaInferenceException caught) { return Observe(caught, cause); }
    }

    public static int ThrowXmlSchemaValidation(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Xml.Schema.XmlSchemaValidationException();
            if (x < 0) throw new System.Xml.Schema.XmlSchemaValidationException(Text(x), cause);
            throw new System.Xml.Schema.XmlSchemaValidationException(Text(x));
        }
        catch (System.Xml.Schema.XmlSchemaValidationException caught) { return Observe(caught, cause); }
    }

    public static int ThrowXPath(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Xml.XPath.XPathException();
            if (x < 0) throw new System.Xml.XPath.XPathException(Text(x), cause);
            throw new System.Xml.XPath.XPathException(Text(x));
        }
        catch (System.Xml.XPath.XPathException caught) { return Observe(caught, cause); }
    }

    public static int ThrowXml(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Xml.XmlException();
            if (x < 0) throw new System.Xml.XmlException(Text(x), cause);
            throw new System.Xml.XmlException(Text(x));
        }
        catch (System.Xml.XmlException caught) { return Observe(caught, cause); }
    }

    public static int ThrowXsltCompile(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Xml.Xsl.XsltCompileException();
            if (x < 0) throw new System.Xml.Xsl.XsltCompileException(Text(x), cause);
            throw new System.Xml.Xsl.XsltCompileException(Text(x));
        }
        catch (System.Xml.Xsl.XsltCompileException caught) { return Observe(caught, cause); }
    }

    public static int ThrowXslt(int x)
    {
        Exception cause = Cause(x);
        try
        {
            if (x == 0) throw new System.Xml.Xsl.XsltException();
            if (x < 0) throw new System.Xml.Xsl.XsltException(Text(x), cause);
            throw new System.Xml.Xsl.XsltException(Text(x));
        }
        catch (System.Xml.Xsl.XsltException caught) { return Observe(caught, cause); }
    }
}
