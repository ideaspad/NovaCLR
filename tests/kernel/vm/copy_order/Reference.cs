using System;
using TransferOrder;

if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8)
    throw new InvalidOperationException("Require Microsoft .NET 10.0.14 x64");

static void Check(Func<int, int> operation, int input, int expected)
{
    int observed = operation(input);
    if (observed != expected)
        throw new InvalidOperationException($"{operation.Method.Name}({input}) returned {observed}, expected {expected}");
    Console.WriteLine($"{operation.Method.Name} {input} {observed}");
}

// Independent small snapshots. Each decimal digit is a distinct field position.
// Overlap adds a final digit for identity after a mutation via the destination.
int[] prefix = [1234567, 1284567, 1280567, 1280967, 1280937];
int[] overlap = [23455673, 12345679, 12234579, 12323459];
int[] up = [0, 20000, 23000, 23400, 23450];
for (int i = 0; i <= 4; ++i)
{
    if (i < 4)
    {
        Check(Copies.FailureAt, i, prefix[i]);
        Check(Copies.ReliableAt, i, prefix[0]);
        Check(Copies.Overlap, i, overlap[i]);
        Check(Copies.ReliableOverlap, i, overlap[i]);
    }
    Check(Copies.Incompatible, i, prefix[0]);
    Check(Copies.ReliableValidElements, i, prefix[0]);
    Check(Copies.ValidElements, i, prefix[i]);
    Check(Copies.ReliableUp, i, up[i]);
}
foreach (int x in new[] { 8, 2, 6 })
{
    Check(Copies.MoveLeft, x, 349967 + x * 1000000);
    Check(Copies.MoveRight, x, 1990457 + x * 1000);
    Check(Copies.KeepSame, x, 1230567 + x * 1000);
    Check(Copies.ReliableLeft, x, 349967 + x * 1000000);
    Check(Copies.ReliableRight, x, 1990457 + x * 1000);
    Check(Copies.ExactDown, x, 1200937 + x * 10000);
    Check(Copies.ReliableWiden, x, 3450 + x * 10000);
    Check(Copies.IncompatibleZero, x, 1230567 + x * 1000);
    Check(Copies.GuaranteedOnly, x, 1230567 + x * 1000);
}
