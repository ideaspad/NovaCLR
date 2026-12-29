"""Planning ownership for public declarations only. No execution status is inferred."""

# Match outer declaring type names, including all arities and nested types.
# System.Runtime's root namespace spans many independent tasks.
RUNTIME = {
    24: "AppDomain AppDomainSetup AssemblyLoadEventArgs AssemblyLoadEventHandler LoaderOptimization "
        "LoaderOptimizationAttribute ResolveEventArgs ResolveEventHandler",
    25: "TypedReference",
    26: "IntPtr UIntPtr Void ArgIterator",
    27: "Object ThreadStaticAttribute ContextStaticAttribute",
    28: "ValueType Enum Nullable Tuple TupleExtensions ValueTuple FlagsAttribute",
    30: "UnhandledExceptionEventArgs UnhandledExceptionEventHandler",
    31: "Array ArraySegment Buffer Index Range Span ReadOnlySpan Memory ReadOnlyMemory",
    32: "Char CharEnumerator String StringComparison StringComparer StringSplitOptions "
        "FormattableString IFormattable ICustomFormatter IFormatProvider ISpanFormattable "
        "IUtf8SpanFormattable",
    33: "Delegate MulticastDelegate EventArgs EventHandler Action Func Comparison Predicate Converter",
    34: "Boolean Byte SByte Int16 UInt16 Int32 UInt32 Int64 UInt64 Int128 UInt128 Single Double Half "
        "Decimal Math MathF MidpointRounding IParsable ISpanParsable IUtf8SpanParsable",
    35: "GC GCCollectionMode GCGenerationInfo GCKind GCMemoryInfo GCNotificationStatus IDisposable "
        "WeakReference",
    36: "Activator Attribute AttributeTargets AttributeUsageAttribute ModuleHandle Type TypeCode "
        "RuntimeTypeHandle RuntimeMethodHandle RuntimeFieldHandle RuntimeArgumentHandle",
    38: "IAsyncDisposable IAsyncResult AsyncCallback Progress IProgress",
    39: "HashCode IComparable IEquatable",
    41: "Base64FormattingOptions StringNormalizationExtensions",
    42: "DateOnly DateTime DateTimeKind DateTimeOffset DayOfWeek TimeOnly TimeProvider TimeSpan "
        "TimeZone TimeZoneInfo Guid",
    47: "BitConverter Convert IConvertible DBNull SerializableAttribute NonSerializedAttribute",
    48: "AppContext Environment EnvironmentVariableTarget OperatingSystem PlatformID",
}
ROOT_TYPES = {t: task for task, group in RUNTIME.items() for t in group.split()}

# Longest namespace boundary first. Never match System.IO.* against System.IObservable.
NAMESPACES = {
    "System.Runtime.Loader": 24, "System.Configuration.Assemblies": 24,
    "System.Runtime.ExceptionServices": 30, "System.Dynamic": 33, "Microsoft.CSharp.RuntimeBinder": 33,
    "System.Numerics": 34, "System.Runtime.Intrinsics": 34, "Microsoft.Win32.SafeHandles": 35,
    "System.Reflection": 36, "System.Threading": 37, "System.Timers": 37,
    "System.Threading.Tasks": 38, "System.Threading.Channels": 38,
    "System.Collections": 39, "System.Buffers": 39, "System.Linq": 40, "System.Reflection.Emit": 40,
    "System.Text": 41, "System.Buffers.Text": 41, "System.Globalization": 41, "System.Resources": 41,
    "System.Runtime.InteropServices": 43, "System.IO": 44, "System.Formats.Tar": 44,
    "System.Net": 45, "System.Security": 46, "System.Formats.Asn1": 47, "System.Data": 47,
    "System.Text.Json": 47, "System.Xml": 47, "System.Runtime.Serialization": 47,
    "Microsoft.Win32": 48, "System.Diagnostics": 48, "System.Runtime.Versioning": 48,
}


def owner(item):
    assembly = item["assembly"]
    outer = item["type"].partition("+")[0]
    namespace, _, simple = outer.rpartition(".")
    name = simple.partition("`")[0]
    if assembly == "System.Runtime" and namespace == "System":
        if name.startswith("Uri") or name.endswith("UriParser"):
            return 45
        if name.endswith("Exception"):
            return 30
        return ROOT_TYPES.get(name, 49)
    if assembly == "System.Console":
        return 44
    if assembly in ("Microsoft.Win32.Primitives", "System.Web.HttpUtility"):
        return 48 if assembly == "Microsoft.Win32.Primitives" else 45
    if assembly == "System.Threading.AccessControl":
        return 46
    if assembly == "System.ComponentModel.TypeConverter" and (
        name.endswith("Converter") or name in {"TypeDescriptor", "ICustomTypeDescriptor",
                                              "TypeDescriptionProvider", "ITypeDescriptorContext"}
    ):
        return 47
    if namespace == "System.Reflection" and name == "Assembly" and (
        item["name"].startswith("Load") or item["name"] == "GetSatelliteAssembly"
    ):
        return 24
    if namespace == "System.Threading" and name.startswith("Cancellation"):
        return 38
    if namespace == "System.Collections.Generic" and name in ("IAsyncEnumerable", "IAsyncEnumerator"):
        return 38
    if namespace == "System.Runtime.InteropServices" and name in {
        "SafeHandle", "CriticalHandle", "GCHandle", "GCHandleType", "WeakGCHandle", "PinnedGCHandle"
    }:
        return 35
    if namespace == "System.Runtime":
        if name.startswith("GC") or name in ("DependentHandle", "MemoryFailPoint"):
            return 35
    if namespace == "System.Runtime.CompilerServices":
        if name.startswith(("CallSite", "RuleCache")) or name == "DynamicAttribute":
            return 33
        if name.startswith(("Async", "Configured", "PoolingAsync")) or name in {
            "TaskAwaiter", "ValueTaskAwaiter", "YieldAwaitable", "IAsyncStateMachine",
            "INotifyCompletion", "ICriticalNotifyCompletion", "EnumeratorCancellationAttribute"
        }:
            return 38
        if name.startswith(("Unsafe", "CallConv")):
            return 43
        if name.startswith("InlineArray"):
            return 31
        if name in ("RuntimeHelpers", "RuntimeFeature", "MethodImplOptions", "MethodImplAttribute"):
            return 51
        if name == "ConditionalWeakTable":
            return 35
        if name == "ITuple":
            return 28
        if "InterpolatedString" in name or name == "FormattableStringFactory":
            return 32
    if namespace == "System.Globalization" and ("Calendar" in name or name in {
        "ISOWeek", "DateTimeFormatInfo", "DateTimeStyles", "TimeSpanStyles", "DaylightTime"
    }):
        return 42
    if namespace == "System.Text" and name in {
        "Rune", "SpanLineEnumerator", "SpanRuneEnumerator", "StringBuilder",
        "StringRuneEnumerator", "CompositeFormat"
    }:
        return 32
    if assembly == "System.Memory" and namespace in ("System", "System.Buffers.Binary"):
        return 39 if name == "SequencePosition" else 31
    if namespace == "System.Buffers" and name in {
        "MemoryHandle", "MemoryManager", "IPinnable", "IMemoryOwner", "SpanAction", "ReadOnlySpanAction"
    }:
        return 31
    while namespace:
        if namespace in NAMESPACES:
            return NAMESPACES[namespace]
        namespace = namespace.rpartition(".")[0]
    return 49
