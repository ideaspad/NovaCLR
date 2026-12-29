using System;
using System.Runtime.InteropServices;

public static class BorrowExtensions
{
    extension<T>(ref T slot) where T : struct
    {
        public T Replace(scoped in T next)
        {
            var prior = slot;
            slot = next;
            return prior;
        }

        public void Exchange(scoped ref T other)
        {
            T previous = slot;
            slot = other;
            other = previous;
        }

        public T Take()
        {
            T old = slot;
            slot = default;
            return old;
        }

        public void Copy(out T snapshot)
        {
            snapshot = slot;
        }
    }

    extension<T>(T) where T : struct
    {
        public static T EmptySlot => default;
    }

    public static T Observe<T>(scoped ref readonly T source) where T : struct => source;

    public static void ExchangeAndThrow<T>(scoped ref T left, scoped ref T right) where T : struct
    {
        left.Exchange(ref right);
        throw new InvalidOperationException();
    }

    // Interop [In] may describe a writable ref. This is not a C# in marker.
    public static void InOnly<T>([In] ref T item) where T : struct
    {
        item = default;
    }

    public static void Relay<T>(scoped ref T target, scoped in T next, out T old) where T : struct
    {
        old = target.Replace(in next);
    }
}


// Force distinct MethodSpecs of one MethodDef in the same verification pass.
public static class WidthCases
{
    public static int Narrow(int x)
    {
        sbyte a = unchecked((sbyte)x), b = unchecked((sbyte)(x + 128));
        byte c = unchecked((byte)(x + 7)), d = unchecked((byte)(x - 1));
        short e = unchecked((short)(x - 9)), f = unchecked((short)(x + 32768));
        ushort g = unchecked((ushort)(x + 17)), h = unchecked((ushort)(x - 127));
        BorrowExtensions.Relay(ref a, in b, out var priorA);
        BorrowExtensions.Relay(ref c, in d, out var priorC);
        BorrowExtensions.Relay(ref e, in f, out var priorE);
        BorrowExtensions.Relay(ref g, in h, out var priorG);
        return unchecked(a + 3 * c + 5 * e + 7 * g + priorA + 11 * priorC + 13 * priorE + 17 * priorG);
    }

    public static int Wide(int x)
    {
        long a = (long)x << 32, b = (long)(x + 23) << 32;
        ulong c = unchecked((ulong)(x - 5)) << 32, d = unchecked((ulong)(x + 31)) << 32;
        BorrowExtensions.Relay(ref a, in b, out var priorA);
        BorrowExtensions.Relay(ref c, in d, out var priorC);
        return unchecked((int)(a >> 32) + 3 * (int)(c >> 32) + 5 * (int)(priorA >> 32) + 7 * (int)(priorC >> 32));
    }
}
