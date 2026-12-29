using System;

// x == 123 is outside the five canonical inputs. Only the other branch's
// escape routine is a witness even though SRM can see both references.
public static class SelectiveSignCases
{
    public static int Score(int x)
    {
        string text = x < 0 ? "a b/c" : "a b";
#pragma warning disable SYSLIB0013 // The obsolete overload is itself the declaration under observation.
        string escaped = x == 123 ? Uri.EscapeDataString(text) : Uri.EscapeUriString(text);
#pragma warning restore SYSLIB0013
        return escaped.Length + Math.Sign(x);
    }
}
