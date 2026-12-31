using Nova.Tests;
using System;

// Separate .NET process. No observer code is passed to the runtime under test.
Console.WriteLine(LiteralCases.Shared(0));
Console.WriteLine(LiteralCases.ThrowMessage(-9));
Console.WriteLine(LiteralCases.ThrowMessage(17));
Console.WriteLine(LiteralCases.ThrowCustom(27));
Console.WriteLine(LiteralCases.ThrowCustom(-4));
Console.WriteLine(LiteralCases.ThrowRange(1));
Console.WriteLine(LiteralCases.ThrowNull(2));
Console.WriteLine(LiteralCases.ThrowOverflow(3));
Console.WriteLine(LiteralCases.ThrowInvalid(4));
Console.WriteLine(LiteralCases.EmptyMatch(0));
Console.WriteLine(LiteralCases.ResourceFallback(0));
Console.WriteLine(LiteralCases.ResourceFallback(1));
Console.WriteLine(LiteralCases.FillRange(-1));
Console.WriteLine(LiteralCases.FillRange(0));
Console.WriteLine(LiteralCases.FillRange(1));
