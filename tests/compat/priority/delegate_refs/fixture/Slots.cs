using System;

public static class SlotCases
{
    public delegate int Callback(int value);

    private sealed class Receiver
    {
        private int total;
        public int Add(int value) => total = unchecked(total + value);
        public int Subtract(int value) => total = unchecked(total - value);
    }

    public static int Exercise(int x)
    {
        var target = new Receiver();
        Callback add = target.Add;
        Callback subtract = target.Subtract;
        Callback rebound = target.Add;
        // Keep actual operands assignable to MulticastDelegate in every
        // image, including the version with narrower operator parameters.
        MulticastDelegate first = x < 0 ? add : add + subtract;
        MulticastDelegate second = x < 0 ? rebound : rebound + subtract;
        MulticastDelegate other = x < 0 ? subtract : subtract + add;
        int flags = ((Delegate)first == second ? 1 : 0)
                  | ((Delegate)first != other ? 2 : 0)
                  | (first.Equals(second) ? 4 : 0)
                  | (first.GetHashCode() == second.GetHashCode() ? 8 : 0);
        return flags ^ (first.GetInvocationList().Length << 4) ^ ((Callback)first)(x);
    }
}
