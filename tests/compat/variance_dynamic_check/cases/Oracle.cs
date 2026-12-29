using System;

public static class Oracle
{
    public static void Main()
    {
        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
        (string Name, Func<int, int> Fn)[] entries =
        {
            ("CustomCovariantCrossAssembly", VarianceCheckApp.CustomCovariantCrossAssembly),
            ("CustomContravariantAndDiamond", VarianceCheckApp.CustomContravariantAndDiamond),
            ("LocalVarianceAndInvariance", VarianceCheckApp.LocalVarianceAndInvariance),
            ("BclGenericInterfaceVariance", VarianceCheckApp.BclGenericInterfaceVariance),
            ("ArrayCovarianceIsInstAndCast", VarianceCheckApp.ArrayCovarianceIsInstAndCast),
            ("CovariantArrayStelemRefMismatch", VarianceCheckApp.CovariantArrayStelemRefMismatch),
            ("TypeAssignableCustomInterfaces", VarianceCheckApp.TypeAssignableCustomInterfaces),
            ("TypeAssignableBclAndArrays", VarianceCheckApp.TypeAssignableBclAndArrays),
            ("NullAndTwinIsolation", VarianceCheckApp.NullAndTwinIsolation),
            ("RuntimeGetTypeAssignableParity", VarianceCheckApp.RuntimeGetTypeAssignableParity),
        };
        foreach (var e in entries)
        {
            Console.Write("VarianceCheckApp\t" + e.Name);
            foreach (int input in inputs) Console.Write("\t" + e.Fn(input));
            Console.WriteLine();
        }
    }
}
