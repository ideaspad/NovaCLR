using System;
using Pinned;

if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();
foreach (int x in new[] { -7, 0, 13 }) {
    if (Cases.Scalar(x) != x + 2 || Cases.Aggregate(x) != x + 2 ||
        Cases.Indirect(x) != x || Cases.Plain(x) != x + 2 || Cases.PinnedArray(x) != x + 2) throw new InvalidOperationException();
}

