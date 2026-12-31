using System.Runtime.CompilerServices;
namespace Unrelated;
public static class Exercises {
    public static int Null(int x) => Unsafe.IsNullRef(ref Unsafe.NullRef<int>()) ? x + 3 : -1;
    public static int Local(int x) => Unsafe.IsNullRef(ref x) ? -1 : x + 3;
    public static int Cell(int x) {
        byte[] a = new byte[3];
        return Unsafe.IsNullRef(ref a[0]) ? -1 : x + 3;
    }
    public static int Same(int x) {
        int[] data = new int[2];
        if (Unsafe.AreSame(ref data[0], ref data[1])) return -2;
        if (!Unsafe.AreSame(ref data[1], ref data[1])) return -3;
        return x + 9;
    }
    public static int Conditional(int x) =>
        (x > 0 ? Unsafe.IsNullRef(ref x) : Unsafe.IsNullRef(ref Unsafe.NullRef<int>())) ? x + 5 : x - 5;
    public static int Bad(int x) => Unsafe.NullRef<int>() + x;
    public static int Object(int x) => Unsafe.IsNullRef(ref Unsafe.NullRef<object>()) ? x + 5 : -2;
    public static int Exchange(int x) {
        object obj = new object();
        object target = null;
        return System.Threading.Interlocked.Exchange(ref target, obj) == null ? x + 7 : -2;
    }
}
