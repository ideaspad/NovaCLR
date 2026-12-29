namespace Models;

// The same qualified type, constructor, method and field names as FieldBase.
// Both images deliberately start with this TypeDef and its first two fields.
public class Root
{
    public readonly int Seed;
    public int Value;

    public Root(int seed)
    {
        Seed = seed - 13;
        Value = seed + 99;
    }

    public int Read() => Seed - Value;
}

// FieldClient references only Descendant. Prefix has no caller TypeRef.
public class Prefix
{
    public int Value;

    protected Prefix(int input)
    {
        Value = input - 8;
    }
}

public sealed class Descendant : Prefix
{
    public new int Value;

    public Descendant(int input) : base(input)
    {
        Value = input + 11;
    }

    public int Sum() => base.Value + Value;
}
