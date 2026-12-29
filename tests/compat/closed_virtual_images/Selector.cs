namespace Selection;

public class Selector<T>
{
    public virtual U Pick<U>(T seed, U left, U right) => left;
    public virtual U Pick<U>(U first, T middle, U last) => last;
}
