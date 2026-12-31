using System;
using System.Reflection;
using Boundary;

foreach (var method in typeof(Cases).GetMethods(BindingFlags.Public | BindingFlags.Static))
    foreach (int x in new[] {0, 3, 4}) {
        try {
            var result = method.Invoke(null, new object[]{x});
            Console.WriteLine($"{method.Name},{x},{result}");
        } catch (TargetInvocationException error) when (error.InnerException is TypeLoadException) {
            Console.WriteLine($"{method.Name},{x},TypeLoadException");
        }
    }
