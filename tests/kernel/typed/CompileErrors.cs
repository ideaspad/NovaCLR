using System;

public sealed class InvalidStorage
{
#if TYPED_FIELD
    public TypedReference Field;
#elif TYPED_ARRAY
    public TypedReference[] Items;
#elif GENERIC_VARARGS
    public static void Generic<T>(__arglist) { }
#endif
}
