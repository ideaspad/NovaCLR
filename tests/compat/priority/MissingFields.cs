using System;

public static class MissingFieldsCases
{
    private sealed class MemberError : MissingMemberException
    {
        public int Exercise(int x)
        {
            if (ClassName != null || MemberName != null || Signature != null) return -1;
            ClassName = "Widget";
            MemberName = "Updated";
            var other = new MemberError();
            other.ClassName = "Second";
            if (ClassName != "Widget" || MemberName != "Updated" ||
                other.MemberName != null || other.Signature != null) return -2;
            int result = Message.Length;
            var buffer = new byte[2];
            buffer[0] = unchecked((byte)x);
            Signature = buffer;
            Signature[1] = unchecked((byte)~x);
            result += Signature[0] * 3 + buffer[1] * 5 + Message.Length;
            if (other.Signature != null) return -3;
            Signature = null;
            MemberName = null;
            ClassName = null;
            if (Signature != null || MemberName != null || ClassName != null) return -4;
            return result + Message.Length;
        }
    }

    private sealed class FieldError : MissingFieldException
    {
        public int Exercise(int x)
        {
            ClassName = "Widget";
            MemberName = "state";
            Signature = new byte[1];
            Signature[0] = unchecked((byte)x);
            int n = Signature[0] + ClassName.Length + MemberName.Length;
            return n + Message.Length;
        }
    }

    private sealed class MethodError : MissingMethodException
    {
        public int Exercise(int x)
        {
            ClassName = "Widget";
            MemberName = "Reset";
            Signature = new byte[1];
            Signature[0] = unchecked((byte)~x);
            int n = Signature[0] + ClassName.Length + MemberName.Length;
            Signature = null;
            return n + Message.Length;
        }
    }

    public static int Member(int x) => new MemberError().Exercise(x);
    public static int Field(int x) => new FieldError().Exercise(x);
    public static int Method(int x) => new MethodError().Exercise(x);
}
