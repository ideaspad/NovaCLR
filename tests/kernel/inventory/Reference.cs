using System;
using System.Reflection;

if (Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException("Wrong .NET runtime");
var type = Assembly.LoadFrom(args[0]).GetType(args[1], throwOnError: true)!;
var method = type.GetMethod(args[2], BindingFlags.Static | BindingFlags.Public, Type.EmptyTypes)!;
Console.WriteLine((int)method.Invoke(null, null)!);
