using System;
using System.Runtime.InteropServices;

#if IMPORTED
[assembly: ImportedFromTypeLib("Shapes")]
#elif PRIMARY
[assembly: PrimaryInteropAssembly(1, 0)]
#endif

namespace Shapes;

#if IDENTIFIED
[TypeIdentifier("SameScope", "SamePoint")]
#endif
public struct Point { public int X; }

public sealed class MarkAttribute<T> : Attribute { }
[Mark<int>]
public sealed class Marker { }

[ComImport, Guid("22036611-8DB6-4844-98F2-63C84D9BA01C"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface IImported { }

public sealed class Cell<T> { }
public class Box<T>
{
    public sealed class Leaf<U> { }
}
public delegate int Handler<T>(T item);
