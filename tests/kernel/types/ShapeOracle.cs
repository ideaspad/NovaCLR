using System;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.CompilerServices;

class ShapeOracle
{
    const BindingFlags Internal = BindingFlags.Static | BindingFlags.NonPublic;

    static int Offset(object instance, FieldInfo field)
    {
        var method = new DynamicMethod("Offset", typeof(int), new[] { typeof(object) }, field.Module, true);
        var il = method.GetILGenerator();
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Castclass, field.DeclaringType);
        il.Emit(OpCodes.Ldflda, field);
        il.Emit(OpCodes.Ldarg_0);
        il.Emit(OpCodes.Call, typeof(RuntimeHelpers).GetMethod("GetRawData", Internal));
        il.Emit(OpCodes.Sub);
        il.Emit(OpCodes.Conv_I4);
        il.Emit(OpCodes.Ret);
        return method.CreateDelegate<Func<object, int>>()(instance);
    }

    static void Measure(string name)
    {
        var type = typeof(object).Assembly.GetType(name, true);
        // The observer reads field positions without opening an OS handle,
        // activating an event provider or invoking an incomplete finalizer.
        var instance = RuntimeHelpers.GetUninitializedObject(type);
        GC.SuppressFinalize(instance);
        var size = typeof(RuntimeHelpers).GetMethod("GetRawObjectDataSize", Internal);
        Console.WriteLine("{0} raw {1}", name, size.Invoke(null, new[] { instance }));
        for (var owner = type; owner != typeof(object); owner = owner.BaseType)
        {
            foreach (var field in owner.GetFields(BindingFlags.Instance | BindingFlags.NonPublic |
                                                  BindingFlags.Public | BindingFlags.DeclaredOnly))
                Console.WriteLine("{0} {1} {2}", owner.Name, field.Name, Offset(instance, field));
        }
    }

    static void Main()
    {
        Measure("Microsoft.Win32.SafeHandles.SafeWaitHandle");
        Measure("System.Buffers.ArrayPoolEventSource");
        Measure("System.Diagnostics.Tracing.EventSource");
    }
}
