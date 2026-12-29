using System;

namespace Foundation;

public abstract class Parent : Exception
{
    public int Value;
    protected Parent() { }
    protected Parent(string text) : base(text) { }
    protected Parent(string text, Exception cause) : base(text, cause) { }
}

public sealed class Sibling : Parent
{
    public int Code;
    public Sibling(string text, Exception cause) : base(text, cause) { }
}
