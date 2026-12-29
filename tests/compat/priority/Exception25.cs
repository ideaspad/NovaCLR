using System;
using System.ComponentModel;
using System.Globalization;
using System.Security;
using System.Text.RegularExpressions;
using System.Threading;
using System.Xml.Schema;

public static class Exception25Cases
{
    private static int Hash(string s)
    {
        if (s == null) return -1;
        var h = 11;
        for (int n = 0; n < s.Length; n++) h = h * 37 + s[n];
        return h;
    }

    public static int CultureId(int x)
    {
        try { throw new CultureNotFoundException("id", x, x == 0 ? null : "invalid"); }
        catch (CultureNotFoundException e) {
            return Hash(e.ParamName) + e.InvalidCultureId.GetValueOrDefault(13) + Hash(e.Message) + Hash(e.InvalidCultureName);
        }
    }

    public static int CultureName(int x)
    {
        var e = new CultureNotFoundException("lang", x == 0 ? null : "", "invalid");
        var f = new CultureNotFoundException("id", "invalid");
        return Hash(e.Message) + Hash(e.InvalidCultureName) + e.InvalidCultureId.GetValueOrDefault(17) + Hash(f.Message);
    }

    public static int CultureInner(int x)
    {
        var cause = new Exception("cause");
        var a = new CultureNotFoundException(null, x, cause);
        var b = new CultureNotFoundException("error", "lang", cause);
        return Hash(a.Message) + Hash(b.Message) + Hash(b.InvalidCultureName) + Hash(a.ParamName)
            + (a.InnerException == b.InnerException ? 7 : -1) + a.InvalidCultureId.Value;
    }

    public static int Abandoned(int x)
    {
        var a = new AbandonedMutexException(x, null);
        var b = new AbandonedMutexException("lost", x + 2, null);
        return a.MutexIndex + b.MutexIndex + new AbandonedMutexException().MutexIndex + Hash(a.Message)
            + Hash(b.Message) + (a.Mutex == null ? 9 : 7);
    }

    public static int AbandonedCatch(int x)
    {
        try { throw new AbandonedMutexException("failed", new Exception("why"), x, null); }
        catch (AbandonedMutexException e) { return e.MutexIndex + Hash(e.InnerException.Message) + e.HResult; }
    }

    public static int RegexTimeout(int x)
    {
        try { throw new RegexMatchTimeoutException(x == 0 ? null : "data", "abc", TimeSpan.FromTicks(x)); }
        catch (RegexMatchTimeoutException e) {
            return Hash(e.Input) + Hash(e.Pattern) + (int)e.MatchTimeout.Ticks + Hash(e.Message);
        }
    }

    public static int RegexDefaults(int x)
    {
        var e = new RegexMatchTimeoutException("error", new Exception("cause"));
        return Hash(e.Input) + Hash(e.Pattern) + (int)e.MatchTimeout.Ticks + x;
    }

    public static int SecurityText(int x)
    {
        var e = new SecurityException("error", TypedReference.GetTargetType(__makeref(x)), "initial");
        var state = Hash(e.PermissionState);
        e.PermissionState = x == 0 ? null : "state";
        e.RefusedSet = "refused";
        e.GrantedSet = "granted";
        e.Url = "file";
        return state + Hash(e.PermissionState) + Hash(e.RefusedSet) + Hash(e.GrantedSet) + Hash(e.Url);
    }

    public static int SecurityObjects(int x)
    {
        var e = new SecurityException("failed", TypedReference.GetTargetType(__makeref(x)));
        e.Demanded = x;
        e.DenySetInstance = x + 1;
        e.PermitOnlySetInstance = x + 2;
        try { throw e; }
        catch (SecurityException error) {
            return (int)error.Demanded + (int)error.DenySetInstance * 3 + (int)error.PermitOnlySetInstance * 7;
        }
    }

    public static int SecurityDefaults(int x)
    {
        var e = new SecurityException();
        e.Method = null;
        e.FailedAssemblyInfo = null;
        e.PermissionType = TypedReference.GetTargetType(__makeref(x));
        if ((object)e.Method != null || e.FailedAssemblyInfo != null || (object)e.PermissionType == null) return -1;
        return x + Hash(e.Message);
    }

    public static int Schema(int x)
    {
        var e = new XmlSchemaValidationException("invalid");
        if (e.SourceObject != null || e.SourceSchemaObject != null) return 1;
        return x + Hash(e.Message);
    }

    public static int License(int x)
    {
        var type = TypedReference.GetTargetType(__makeref(x));
        var a = new LicenseException(type);
        var b = new LicenseException(type, "obj");
        return Hash(a.Message) + Hash(b.Message) + ((object)b.LicensedType != null ? x : -1);
    }

    public static int LicenseCatch(int x)
    {
        var type = TypedReference.GetTargetType(__makeref(x));
        var a = new LicenseException(type, null, "failed");
        try { throw new LicenseException(type, null, null, a); }
        catch (LicenseException e) { return Hash(e.Message) + Hash(e.InnerException.Message) + e.HResult + x; }
    }
}
