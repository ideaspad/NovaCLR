using System.Diagnostics;
using System.Runtime.Versioning;
using System.Text;

public static class ProcessStart25Cases
{
    public static int Defaults(int x)
    {
        var info = new ProcessStartInfo();
        if (info.FileName.Length != 0 || info.Arguments.Length != 0 ||
            info.WorkingDirectory.Length != 0 || info.Verb.Length != 0 ||
            info.UserName.Length != 0) return x + 1;
        if (info.RedirectStandardInput || info.RedirectStandardOutput ||
            info.RedirectStandardError || info.ErrorDialog ||
            info.CreateNoWindow || info.UseShellExecute) return x + 2;
        if (info.StandardInputEncoding != null || info.StandardOutputEncoding != null ||
            info.StandardErrorEncoding != null || info.ErrorDialogParentHandle != 0) return x + 3;
        return x;
    }

    public static int Aliases(int x)
    {
        var first = new ProcessStartInfo("alpha", "one");
        var other = new ProcessStartInfo("beta");
        var target = (x & 1) != 0 ? first : other;
        target.FileName = "gamma";
        target.Arguments = "--opt";
        target.WorkingDirectory = "sub";
        target.Verb = "open";
        target.UserName = "sample";
        return unchecked(first.FileName.Length * 101 + other.FileName.Length * 43 +
            first.Arguments.Length * 31 + other.Arguments.Length * 11 +
            first.WorkingDirectory.Length * 7 + other.Verb.Length * 3 + first.UserName.Length + x);
    }

    public static int Reset(int x)
    {
        var info = new ProcessStartInfo(null, (string)null);
        int total = info.FileName.Length + info.Arguments.Length;
        info.FileName = "test";
        info.Arguments = "data";
        info.FileName = null;
        info.Arguments = null;
        info.Verb = null;
        info.WorkingDirectory = null;
        return total + info.FileName.Length + info.Arguments.Length +
            info.WorkingDirectory.Length + info.Verb.Length + x;
    }

    public static int Options(int x)
    {
        var info = new ProcessStartInfo();
        info.UseShellExecute = (x & 1) == 0;
        info.RedirectStandardInput = (x & 2) != 0;
        info.RedirectStandardError = (x & 4) == 0;
        info.RedirectStandardOutput = (x & 8) != 0;
        info.CreateNoWindow = (x & 16) == 0;
        info.ErrorDialog = (x & 32) != 0;
        info.ErrorDialogParentHandle = (nint)x;
        return unchecked((int)info.ErrorDialogParentHandle + (info.UseShellExecute ? 1 : 0) +
            (info.RedirectStandardInput ? 2 : 0) + (info.RedirectStandardError ? 4 : 0) +
            (info.RedirectStandardOutput ? 8 : 0) + (info.CreateNoWindow ? 16 : 0) +
            (info.ErrorDialog ? 32 : 0));
    }

    public static int WindowStyle(int x)
    {
        var info = new ProcessStartInfo("tool");
        if (info.WindowStyle != ProcessWindowStyle.Normal) return -1;
        info.WindowStyle = (ProcessWindowStyle)(x & 3);
        return (int)info.WindowStyle;
    }

    [SupportedOSPlatform("windows")]
    public static int WindowsOptions(int x)
    {
        var info = new ProcessStartInfo();
        if (info.Domain.Length != 0 || info.PasswordInClearText != null ||
            info.LoadUserProfile || info.UseCredentialsForNetworkingOnly ||
            info.CreateNewProcessGroup) return x + 1;
        info.Domain = "example";
        info.PasswordInClearText = "";
        info.LoadUserProfile = (x & 1) != 0;
        info.UseCredentialsForNetworkingOnly = (x & 2) != 0;
        info.CreateNewProcessGroup = (x & 4) != 0;
        return unchecked(x + info.Domain.Length + info.PasswordInClearText.Length +
            (info.LoadUserProfile ? 11 : 0) + (info.UseCredentialsForNetworkingOnly ? 13 : 0) +
            (info.CreateNewProcessGroup ? 17 : 0));
    }

    public static int Encodings(int x)
    {
        var info = new ProcessStartInfo();
        info.StandardInputEncoding = Encoding.ASCII;
        info.StandardOutputEncoding = Encoding.UTF8;
        info.StandardErrorEncoding = info.StandardInputEncoding;
        info.StandardInputEncoding = null;
        return unchecked(x + info.StandardOutputEncoding.GetByteCount("é") * 3 +
            info.StandardErrorEncoding.GetByteCount("é") + (info.StandardInputEncoding == null ? 11 : 0));
    }
}
