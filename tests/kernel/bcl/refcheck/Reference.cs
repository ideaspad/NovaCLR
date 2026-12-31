using System;
using System.Globalization;
using System.Runtime.InteropServices;
using Unrelated;

internal static class Reference
{
    private static int Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || !OperatingSystem.IsWindows()
            || RuntimeInformation.ProcessArchitecture != Architecture.X64)
            return 2;

        Console.WriteLine("method,input,result");
        foreach (Func<int, int> call in new Func<int, int>[] {
            Exercises.DefaultCase, Exercises.Default, Exercises.Direct, Exercises.Branch,
            Exercises.Read, Exercises.Objects, Exercises.Forward, Exercises.Dict,
            Exercises.BadResult, Exercises.WrongBranch
        })
        {
            foreach (int x in new[] {13, -9, 0, int.MinValue, int.MaxValue})
            {
                string result;
                try
                {
                    result = call(x).ToString(CultureInfo.InvariantCulture);
                }
                catch (NullReferenceException error)
                {
                    result = error.GetType().FullName;
                }
                Console.WriteLine(FormattableString.Invariant($"{call.Method.Name},{x},{result}"));
            }
        }
        return 0;
    }
}
