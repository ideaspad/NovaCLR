using System;
using System.IO;
using Boxed;

if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();
using var runs = File.CreateText("expected.tsv");
foreach (int x in new[] { -9, 0, 1 }) {
    runs.WriteLine($"Left\t{x}\t{Cases.Left(x)}");
    runs.WriteLine($"Right\t{x}\t{Cases.Right(x)}");
    runs.WriteLine($"Numbers\t{x}\t{Cases.Numbers(x)}");
    runs.WriteLine($"Enums\t{x}\t{Cases.Enums(x)}");
}
