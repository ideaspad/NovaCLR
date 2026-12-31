namespace Positions;

public ref struct Slots
{
    public ref int Writable;
    public ref readonly int Readable;
    public readonly ref int Fixed;
    public readonly ref readonly int Frozen;

    public Slots(ref int first, ref int second)
    {
        Writable = ref first;
        Readable = ref second;
        Fixed = ref first;
        Frozen = ref second;
    }
}
