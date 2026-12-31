using System;

namespace Check;

public abstract class Header
{
    public object Root;
    public byte Tag;
    ~Header() { }
}

public class Row : Header
{
    public int Number;
    public object Link;
    public byte Tail;
    public static object Shared;

    public static object Get() => Shared;
}

public class Regular { public object Link; }
public struct Data { public object Link; }
public unsafe sealed class Raw { public int* Value; ~Raw() { } }
public ref struct Borrowed { public ref int Value; }
public class DifferentSlot { public virtual void Finalize(int number) { } }
public class NonVirtual { public void Finalize(int number) { } }

public sealed class ManagedFields
{
    public string Text;
    public int[] Buffer;
    public System.Collections.Generic.List<int> Values;
    ~ManagedFields() { }
}
