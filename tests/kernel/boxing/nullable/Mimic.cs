// Deliberate full-name collision with the framework type. Only this
// assembly's value type is named here, so suppress the conflict warning.
#pragma warning disable CS0436
namespace System
{
    public struct Nullable<T> where T : struct
    {
        public bool HasValue;
        public T Value;
    }
}

namespace Independent
{
    public static class Mimic
    {
        private static System.Nullable<int> Copy(object item) => (System.Nullable<int>)item;

        public static int Impostor(int x)
        {
            object boxed = new System.Nullable<int> { HasValue = false, Value = x };
            System.GC.Collect();
            if (boxed == null) return -999;
            int direct = ((System.Nullable<int>)boxed).Value;
            var copy = Copy(boxed);
            return direct == copy.Value && !copy.HasValue ? direct : -989;
        }
    }
}
