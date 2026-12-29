namespace Linked;

public static class ModuleCaller
{
    public static int Choose(int x) => x == 0 ? 42 : Forward(x);
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    public static int Forward(int x) => ModuleTarget.Read(x);
    public static int Other(int x) => OtherEntry.Read(x);
}
