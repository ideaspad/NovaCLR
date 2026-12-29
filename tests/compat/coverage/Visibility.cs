namespace Visibility;

public abstract class Base
{
    protected Base() { }
    protected internal int Field;
    protected static int SharedField;
    protected const int Literal = 17;
    public int Shared { get; protected set; }
    protected int PrivateSetter { get; private set; }
    protected internal event System.Action Changed { add { } remove { } }
    public void PublicMethod() { }
    private protected void WithinAssembly() { }
    internal void Internal() { }

    protected class FamilyType
    {
        public void Exposed() { }
        public class Nested { }
        private protected class Local { }
    }

    protected internal class Broad { }
    internal class Hidden
    {
        protected void Inaccessible() { }
    }
}

internal class LocalBase
{
    protected class HiddenType
    {
        public int Inaccessible { get; set; }
    }
}
