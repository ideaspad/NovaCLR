using System.Reflection;

#if NEWER
[assembly: AssemblyVersion("1.10.0.0")]
#else
[assembly: AssemblyVersion("1.9.20.1")]
#endif

public interface IVersionMarker {}

public static class Service
{
#if NEWER
    public static int Mix(int value) => value ^ 73;
#else
    public static int Mix(int value) => value ^ 19;
#endif
}
