#nullable disable
#pragma warning disable CS0618, SYSLIB0003, SYSLIB0018, SYSLIB0037, SYSLIB0044, SYSLIB0050
using System;
using System.IO;
using System.Reflection;
using System.Runtime.Loader;
using AssemblyHashAlgorithm = System.Configuration.Assemblies.AssemblyHashAlgorithm;

// Compare the validation order before any legitimate activation or file access.
// No case expects the runtime to open an arbitrary host path.
public static class DomainBoundaryCases
{
    public static int ExecuteFile(int x)
    {
        var domain = AppDomain.CurrentDomain;
        string name = x < 0 ? null : "";
        int mask = 0;
        try { domain.ExecuteAssembly(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyFile") mask |= 1; }
        try { domain.ExecuteAssembly(null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyFile") mask |= 2; }
        try { domain.ExecuteAssembly(name, null, null, AssemblyHashAlgorithm.None); }
        catch (PlatformNotSupportedException) { mask |= 4; }
        return x ^ mask;
    }

    public static int ExecuteName(int x)
    {
        var domain = AppDomain.CurrentDomain;
        const string nullName = null;
        int mask = 0;
        try { domain.ExecuteAssemblyByName(nullName); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyName") mask |= 1; }
        try { domain.ExecuteAssemblyByName(nullName, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyName") mask |= 2; }
        try { domain.ExecuteAssemblyByName((AssemblyName)null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyRef") mask |= 4; }
        try { domain.Load((AssemblyName)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyRef") mask |= 8; }
        return x ^ mask;
    }

    public static int LoadMethods(int x)
    {
        string name = x < 0 ? null : "";
        int mask = 0;
        try { Assembly.LoadFile(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "path") mask |= 1; }
        try { Assembly.LoadFrom(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyFile") mask |= 2; }
        try { Assembly.LoadFrom(name, null, AssemblyHashAlgorithm.None); }
        catch (NotSupportedException) { mask |= 4; }
        try { Assembly.Load((AssemblyName)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyRef") mask |= 8; }
        try { Assembly.LoadWithPartialName(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "partialName") mask |= 16; }
        return x ^ mask;
    }

    public static int ContextMethods(int x)
    {
        var context = AssemblyLoadContext.Default;
        int mask = 0;
        try { AssemblyLoadContext.GetAssemblyName(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyPath") mask |= 1; }
        try { context.LoadFromAssemblyName(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyName") mask |= 2; }
        try { context.LoadFromAssemblyPath(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyPath") mask |= 4; }
        try { context.LoadFromNativeImagePath(null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "nativeImagePath") mask |= 8; }
        try { context.LoadFromStream(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assembly") mask |= 16; }
        try { context.LoadFromStream(null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assembly") mask |= 32; }
        return x ^ mask;
    }

    public static int AssemblyMethods(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var assembly = Assembly.GetExecutingAssembly();
        int mask = 0;
        try { assembly.GetSatelliteAssembly(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "culture") mask |= 1; }
        try { assembly.GetSatelliteAssembly(null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "culture") mask |= 2; }
        try { assembly.LoadModule(null, null); }
        catch (NotImplementedException) { mask |= 4; }
        try { assembly.LoadModule(null, null, null); }
        catch (NotImplementedException) { mask |= 8; }
        try { domain.SetThreadPrincipal(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "principal") mask |= 16; }
        return x ^ mask;
    }

    public static int CreateInstance(int x)
    {
        var domain = AppDomain.CurrentDomain;
        string name = x < 0 ? null : "";
        int mask = 0;
        try { domain.CreateInstance(name, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyName") mask |= 1; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "assemblyName") mask |= 1; }
        try { domain.CreateInstance(name, null, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyName") mask |= 2; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "assemblyName") mask |= 2; }
        try { domain.CreateInstance(name, null, false, 0, null, null, null, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyName") mask |= 4; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "assemblyName") mask |= 4; }
        return x ^ mask;
    }

    public static int CreateInstanceAndUnwrap(int x)
    {
        var domain = AppDomain.CurrentDomain;
        string name = x < 0 ? null : "";
        int mask = 0;
        try { domain.CreateInstanceAndUnwrap(name, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyName") mask |= 1; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "assemblyName") mask |= 1; }
        try { domain.CreateInstanceAndUnwrap(name, null, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyName") mask |= 2; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "assemblyName") mask |= 2; }
        try { domain.CreateInstanceAndUnwrap(name, null, false, 0, null, null, null, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyName") mask |= 4; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "assemblyName") mask |= 4; }
        return x ^ mask;
    }

    public static int CreateInstanceFrom(int x)
    {
        var domain = AppDomain.CurrentDomain;
        string name = x < 0 ? null : "";
        int mask = 0;
        try { domain.CreateInstanceFrom(name, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyFile") mask |= 1; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "path") mask |= 1; }
        try { domain.CreateInstanceFrom(name, null, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyFile") mask |= 2; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "path") mask |= 2; }
        try { domain.CreateInstanceFrom(name, null, false, 0, null, null, null, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyFile") mask |= 4; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "path") mask |= 4; }
        return x ^ mask;
    }

    public static int CreateInstanceFromAndUnwrap(int x)
    {
        var domain = AppDomain.CurrentDomain;
        string name = x < 0 ? null : "";
        int mask = 0;
        try { domain.CreateInstanceFromAndUnwrap(name, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyFile") mask |= 1; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "path") mask |= 1; }
        try { domain.CreateInstanceFromAndUnwrap(name, null, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyFile") mask |= 2; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "path") mask |= 2; }
        try { domain.CreateInstanceFromAndUnwrap(name, null, false, 0, null, null, null, null); }
        catch (ArgumentNullException e) { if (name == null && e.ParamName == "assemblyFile") mask |= 4; }
        catch (ArgumentException e) { if (name != null && e.ParamName == "path") mask |= 4; }
        return x ^ mask;
    }

    public static int InvalidPaths(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var context = AssemblyLoadContext.Default;
        int mask = 0;
        try { Assembly.LoadFile(""); }
        catch (ArgumentException e) { if (e.ParamName == "path") mask |= 1; }
        try { Assembly.LoadFrom(""); }
        catch (ArgumentException e) { if (e.ParamName == "path") mask |= 2; }
        try { AssemblyLoadContext.GetAssemblyName(""); }
        catch (ArgumentException e) { if (e.ParamName == "path") mask |= 4; }
        try { context.LoadFromAssemblyPath("relative"); }
        catch (ArgumentException e) { if (e.ParamName == "assemblyPath") mask |= 8; }
        try { context.LoadFromNativeImagePath("relative", null); }
        catch (ArgumentException e) { if (e.ParamName == "nativeImagePath") mask |= 16; }
        try { domain.ExecuteAssembly(""); }
        catch (ArgumentException e) { if (e.ParamName == "path") mask |= 32; }
        return x ^ mask;
    }

    public static int InvalidNames(int x)
    {
        var domain = AppDomain.CurrentDomain;
        int mask = 0;
        try { domain.ExecuteAssemblyByName(""); }
        catch (ArgumentException e) { if (e.ParamName == "assemblyName") mask |= 1; }
        try { domain.CreateInstanceAndUnwrap("", null); }
        catch (ArgumentException e) { if (e.ParamName == "assemblyName") mask |= 2; }
        try { Assembly.LoadWithPartialName(""); }
        catch (ArgumentException e) { if (e.ParamName == "partialName") mask |= 4; }
        try { domain.ExecuteAssemblyByName(" "); }
        catch (FileLoadException) { mask |= 8; }
        try { domain.CreateInstance(" ", null); }
        catch (FileLoadException) { mask |= 16; }
        return x ^ mask;
    }
}
