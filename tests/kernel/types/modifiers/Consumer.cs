using Other;

public static class Consumer
{
    public static int Run(IValue target, int value) => target.Read(in value);
}
