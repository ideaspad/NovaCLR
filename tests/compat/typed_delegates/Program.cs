using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

var first = new Receiver();
var second = new Receiver();
Action[] callbacks = [Receiver.Static, first.Left, second.Left, first.Right, new Action(first.Left)];
if (callbacks[1] != callbacks[4] || ReferenceEquals(callbacks[1], callbacks[4]))
    throw new InvalidOperationException("Need equivalent but distinct subscriptions");

IEnumerable<string> Words(int length, int alphabet)
{
    yield return "";
    if (length == 0) yield break;
    foreach (var prefix in Words(length - 1, alphabet))
    for (int i = 0; i < alphabet; ++i)
        yield return prefix + (char)('A' + i);
}

Delegate? Build(string word)
{
    Delegate? list = null;
    foreach (char c in word)
        list = Delegate.Combine(list, callbacks[c - 'A']);
    return list;
}

string Describe(Delegate? result, Delegate? source, Delegate? pattern)
{
    if (result is null) return "-";
    if (ReferenceEquals(result, source)) return "=";
    if (ReferenceEquals(result, pattern)) return "+";
    var word = new StringBuilder();
    foreach (var item in result.GetInvocationList())
    {
        var index = Array.FindIndex(callbacks, callback => ReferenceEquals(item, callback));
        if (index < 0) throw new InvalidOperationException("Unexpected subscription");
        word.Append((char)('A' + index));
    }
    return word.ToString();
}

using var output = new StreamWriter(args[0], false, new UTF8Encoding(false));
int count = 0;
foreach (var left in new List<string>(Words(4, 5)) { "ABABA", "EBEBE", "BEAEBAB" })
{
    var a = Build(left);
    foreach (var right in Words(3, 4))
    {
        var b = Build(right);
        var combined = Describe(Delegate.Combine(a, b), a, b);
        var removed = Describe(Delegate.Remove(a, b), a, b);
        var all = Describe(Delegate.RemoveAll(a, b), a, b);
        output.WriteLine($"{(a == null ? "-" : left)} {(b == null ? "-" : right)} {combined} {removed} {(a == b ? 1 : 0)} {(a != b ? 1 : 0)} {all}");
        ++count;
    }
}
Other foreign = Receiver.Static;
if ((Delegate)callbacks[0] == (Delegate)foreign || !((Delegate)callbacks[0] != (Delegate)foreign))
    throw new InvalidOperationException("Different delegate types compared equal");
foreach (var operation in new Func<Delegate?, Delegate?, Delegate?>[]
         { Delegate.Combine, Delegate.Remove, Delegate.RemoveAll })
{
    try
    {
        _ = operation(callbacks[0], foreign);
        throw new InvalidOperationException("Mismatched type accepted");
    }
    catch (ArgumentException error)
    {
        output.WriteLine(error.GetType().FullName);
    }
}
Console.WriteLine($".NET {Environment.Version}: {count} list pairs + 3 type errors");

delegate void Other();
sealed class Receiver
{
    public static void Static() {}
    public void Left() {}
    public void Right() {}
}
