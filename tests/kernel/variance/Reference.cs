using System;
using VariantCalls;
static class Oracle
{
    static void Row(string name, int x, int value) => Console.WriteLine($"{name}\t{x}\t{value}");

    static void Main()
    {
        if (Environment.Version != new Version(10,0,14)) throw new InvalidOperationException();
        foreach (int x in new[] { 0, 7 })
        {
            Row("Covariant", x, Entry.Covariant(x));
            Row("Contravariant", x, Entry.Contravariant(x));
            Row("Mixed", x, Entry.Mixed(x));
            Row("Inherited", x, Entry.Inherited(x));
            Row("ParentInterface", x, Entry.ParentInterface(x));
            Row("ExactWins", x, Entry.ExactWins(x));
            Row("MetadataOrder", x, Entry.MetadataOrder(x));
            Row("ClassLevel", x, Entry.ClassLevel(x));
            Row("Rejects", x, Entry.Rejects(x));
            Row("List", x, Entry.List(x));
            Row("ListSlot", x, Entry.ListSlot(x));
        }
    }
}
