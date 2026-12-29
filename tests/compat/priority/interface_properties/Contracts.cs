namespace PropertyContracts;

public interface IRead
{
    int Value { get; }
}

public interface IWrite
{
    int Value { set; }
}

public interface ICell
{
#if MISMATCH
    uint Value { get; set; }
#else
    int Value { get; set; }
#endif
}

public interface IIndex : ICell
{
    int this[int offset] { get; set; }
    int this[string label] { get; set; }
}

public interface IBox
{
    object Item { get; set; }
}

public interface IDefault
{
    int Base { get; set; }

    int Value
    {
        get => Base + 10;
        set => Base = value * 2;
    }

    int Computed => Value + 7;

    int this[int offset]
    {
        get => Base + offset;
        set => Base = value - offset;
    }
}

public interface ILeft : IDefault
{
    int IDefault.Value
    {
        get => Base + 20;
        set => Base = value * 3;
    }

    int IDefault.this[int offset]
    {
        get => Base + offset + 5;
        set => Base = value - offset - 5;
    }
}

public interface IRight : IDefault
{
#if RUNTIME_CONFLICT
    int IDefault.Value
    {
        get => Base + 30;
        set => Base = value * 5;
    }
#endif
}

public interface IJoin : ILeft, IRight
{
    int IDefault.Value
    {
        get => Base + 40;
        set => Base = value * 7;
    }
}

public interface IReabstract : ILeft
{
#if RUNTIME_CONFLICT
    abstract int IDefault.Value { get; set; }
#else
    int IDefault.Value
    {
        get => Base + 25;
        set => Base = value * 4;
    }
#endif
}

public interface IRestore : IReabstract
{
    int IDefault.Value
    {
        get => Base + 50;
        set => Base = value * 11;
    }
}

public interface IAbstractSlot
{
    int Tag { get; }
}

public interface IFilled : IAbstractSlot
{
    int IAbstractSlot.Tag => 71;
}
