namespace Other;

public interface IValue
{
#if CHANGED
    int Read(ref int x);
#else
    int Read(in int x);
#endif
}
