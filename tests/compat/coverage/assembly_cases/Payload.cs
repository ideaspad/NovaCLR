using System.Reflection;

#if HIGH
[assembly: AssemblyVersion("7.5.13.23")]
#else
[assembly: AssemblyVersion("2.4.6.8")]
#endif

// Both images have the same simple name and resource key.
public sealed class Marker { }
