using System;
using CrossFrame;

if (args.Length != 1) return 1;
foreach (int n in new[] { -3, 0, 7 })
{
    if (args[0] == "all")
    {
        Console.WriteLine($"ViaBase,{n},{Calls.ViaBase(n)}");
        Console.WriteLine($"ViaInterface,{n},{Calls.ViaInterface(n)}");
        Console.WriteLine($"Late,{n},{Calls.Late(n)}");
        Console.WriteLine($"Caught,{n},{Calls.Caught(n)}");
    }
    Console.WriteLine($"OnlyParent,{n},{Calls.OnlyParent(n)}");
    Console.WriteLine($"OnlyBox,{n},{Calls.OnlyBox(n)}");
}
return 0;
