using System;
using System.Reflection;

public static class Oracle
{
    private static readonly int[] Inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
    private static readonly string[] Entries =
    {
        "Control",
        "CallerOverrideClass",
        "CallerSealedAndHidden",
        "CallerBaseDirectAndDelegate",
        "CallerAbstractBase",
        "CallerInterfaceInherited",
        "CallerInterfaceDirect",
        "CallerInterfaceContravariant",
        "CallerScopedOpenGeneric",
        "ObjectArgAndGcRoots",
        "ClassConstraintRefArgs",
        "ConcreteClosedBaseCall",
        "AbstractGenericBaseConcrete",
        "AbstractGenericBaseGenericChild",
        "DelegateEqualityClassAndFace",
        "SaveCallerDelegates",
        "RestoreCallerDelegates",
        "TwinAssemblyIsolation",
        "NullReceiverRecovery",
    };

    public static void Main()
    {
        foreach (string name in Entries)
        {
            var m = typeof(DispatchApp).GetMethod(name, BindingFlags.Public | BindingFlags.Static);
            if (m == null) throw new InvalidOperationException("Missing " + name);
            var del = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), m);
            Console.Write("DispatchApp\t");
            Console.Write(name);
            for (int i = 0; i < Inputs.Length; ++i)
            {
                Console.Write('\t');
                Console.Write(del(Inputs[i]));
            }
            Console.WriteLine();
        }
    }
}
