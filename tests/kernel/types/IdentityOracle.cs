using System;
using System.Reflection;
using System.IO;

if (Environment.Version.ToString() != "10.0.14") throw new Exception("wrong reference");
var argsList = typeof(IdentityInputs).GetMethod("Shape").GetParameters();
for (int i = 0; i < argsList.Length; ++i)
    for (int j = 0; j < argsList.Length; ++j)
    {
        Type a = argsList[i].ParameterType, b = argsList[j].ParameterType;
        if (ReferenceEquals(a,b) != (a == b)) throw new Exception("noncanonical type");
        Console.WriteLine($"{i} {j} {(a == b ? 1 : 0)} {(a.IsEquivalentTo(b) ? 1 : 0)} {a.Assembly.GetName().Name}");
    }

static Type Point(string assembly) =>
    Assembly.LoadFile(Path.GetFullPath(assembly)).GetType("Shapes.Point", true);
Type left = Point("InteropA.dll"), right = Point("InteropB.dll");
Console.Error.WriteLine($"InteropPoint equal={left == right} equivalent={left.IsEquivalentTo(right)}");
