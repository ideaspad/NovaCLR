using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using static StaticRefs;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 2)
{
    throw new ArgumentException("Expected group and seed");
}

int seed = int.Parse(args[1]);
int calls = 0;
int rows = 0;
using var trace = new StreamWriter($"{args[0]}-{seed}.txt");

void Check(Func<int, int> call, int input, int expected)
{
    Run(call, [input], [expected]);
}

void Run(Func<int, int> call, int[] inputs, int[] expected)
{
    int[] values = inputs.Select(call).ToArray();
    if (!values.SequenceEqual(expected))
    {
        throw new InvalidDataException($"{call.Method.Name} returned {string.Join(',', values)}");
    }
    trace.WriteLine($"{call.Method.Name} {inputs.Length} 0 {string.Join(' ', inputs)} {string.Join(' ', values)}");
    calls++;
    rows += inputs.Length;
}

Step Captured(string name)
{
    var field = typeof(StaticRefs).GetField(name, BindingFlags.Static | BindingFlags.NonPublic);
    if (field?.GetValue(null) is not Step callback || callback.Target is null ||
        callback.Method.IsStatic || callback.Target.GetType().GetFields()
            .All(f => f.IsStatic || f.FieldType != typeof(int)))
    {
        throw new InvalidDataException($"Expected a captured integer in {name}");
    }
    return callback;
}

void CheckInitializationFailure(Func<int, int> call, int count)
{
    var initializer = typeof(BrokenRefs).TypeInitializer;
    byte[] code = initializer.GetMethodBody().GetILAsByteArray();
    // The Release fixture ends in div, stsfld <token>, ret.
    int offset = code.Length - 7;
    if (offset < 0 || code[offset] != 0x5b || code[offset + 1] != 0x80 || code[^1] != 0x2a)
    {
        throw new InvalidDataException("Unexpected BrokenRefs initializer shape");
    }
    int[] inputs = Enumerable.Repeat(seed, count).ToArray();
    try
    {
        foreach (int input in inputs)
        {
            call(input);
        }
    }
    catch (TypeInitializationException failure) when (failure.TypeName == nameof(BrokenRefs)
        && failure.InnerException is DivideByZeroException)
    {
        trace.WriteLine($"{call.Method.Name} {count} 6 {string.Join(' ', inputs)} " +
                        $"0x{initializer.MetadataToken:X8} IL_{offset:X4}");
        calls++;
        rows += count;
        return;
    }
    throw new InvalidDataException("Expected the first row to fail during type initialization");
}

switch (args[0])
{
    case "strings":
        Check(TextLength, 0, -1);
        Check(SetText, seed, seed);
        Check(TextLength, 0, seed < 0 ? 3 : 4);
        Run(Letter, [0, 1, 2], seed < 0 ? [0x6d77, 0xd83c, 0xdf0a] : ['w', 'i', 'n']);
        Check(SetText, -seed, -seed);
        Check(Letter, 2, seed < 0 ? 'n' : 0xdf0a);
        break;
    case "arrays":
        Check(Item, 0, -1);
        Check(MakeArray, seed, seed);
        Check(SaveArray, 0, seed);
        Run(ChangeArray, [1, 2, -5], [1 - seed, 3 - seed, -2 - seed]);
        Check(Item, 1, -2 - seed);
        Check(ReleaseArray, 0, 0);
        Check(Item, 0, -1);
        Check(ChangeArray, 4, 2 - seed);
        Check(MakeArray, seed + 3, seed + 3);
        Check(ChangeArray, 1, 3 - seed);
        Check(Item, 1, -seed - 3);
        break;
    case "classes":
        Check(First, 0, -1);
        Check(MakePair, seed, seed);
        Check(Second, 0, seed + 10);
        Check(First, 0, seed);
        Check(SavePair, 0, 0);
        Check(ChangeFirst, 3, seed + 3);
        Check(First, 0, seed + 3);
        Check(ChangeSecond, 2, seed + 8);
        Check(Together, 0, 100 * (seed + 3) + seed + 8);
        Check(MakePair, -seed, -seed);
        Check(ChangeFirst, 7, seed + 10);
        Check(First, 0, -seed);
        Check(Together, 0, 100 * (seed + 10) + 10 - seed);
        break;
    case "delegates":
        Check(IsBound, 0, 0);
        Check(BindStatic, seed, seed);
        Check(IsBound, 0, 1);
        Check(Apply, 1, seed + 1);
        Run(Apply, [2, 3, -4], [seed + 3, seed + 6, seed + 2]);
        Check(Changes, 0, seed + 2);
        Check(Clear, 0, seed + 2);
        Check(IsBound, 0, 0);
        break;
    case "closures":
        Check(IsBound, 0, 0);
        Check(Changes, 0, 0);
        Check(BindClosure, seed, seed);
        Captured("action");
        Check(Apply, 7, seed + 7);
        Run(Apply, [1, -2, 3], [seed + 8, seed + 6, seed + 9]);
        Check(Changes, 0, 4);
        Check(BindClosure, -seed, -seed);
        Check(Apply, 2, 2 - seed);
        Check(Clear, 0, 5);
        Check(IsBound, 0, 0);
        break;
    case "mixed":
        Check(Prepare, seed, 0);
        int order = seed < 0 ? 12 : 21;
        Check(seed < 0 ? StartA : StartB, seed, seed + order / 10);
        Check(History, 0, order / 10);
        Check(seed < 0 ? StartB : StartA, seed, seed + order % 10);
        Check(History, 0, order);
        Check(Label, 0, seed < 0 ? 3 : 4);
        Check(ReadA, 0, seed + 11);
        Check(ReadB, 0, seed + 5);
        Run(Update, [2, -3, 1], [2 * seed + 7, 2 * seed + 4, 2 * seed + 5]);
        Check(Reset, 0, order);
        Check(StartA, 1, 2);
        Check(StartB, 1, 3);
        Check(Label, 0, -1);
        Check(ReadA, 0, 0);
        Check(ReadB, 0, 0);
        Check(Update, seed, seed);
        Check(History, 0, order);
        break;
    case "twins":
        Check(Changes, 0, 0);
        Check(BindTwins, seed, 0);
        Check(BindClosure, seed + 10, seed + 10);
        var left = Captured("left");
        var right = Captured("right");
        var other = Captured("action");
        if (left.Method != right.Method || ReferenceEquals(left.Target, right.Target) ||
            left.Method == other.Method)
        {
            throw new InvalidDataException("Expected two targets of one method and a distinct method");
        }
        Check(Left, 3, seed + 3);
        Check(Right, 5, 5 - seed);
        Check(Apply, -1, seed + 9);
        Check(Both, 2, (seed + 5) * 100 + 3 - seed);
        Check(Left, -seed - 5, 0);
        Check(Right, seed - 3, 0);
        Check(Apply, -seed - 9, 0);
        Check(Left, 7, 7);
        Check(Right, -2, -2);
        Check(Changes, 0, 10);
        Check(MoveRight, seed, seed);
        Check(HasRight, 0, 0);
        Check(Changes, 0, 0);
        Check(Left, 2, 0);
        Check(Apply, 2, 2);
        Check(BindTwins, 0, 2);
        Check(Right, 4, 4);
        Check(Left, 3, 3);
        Check(Changes, 0, 4);
        break;
    case "broken":
        Check(Prepare, seed, 0);
        Check(Attempts, 0, 0);
        Check(Evidence, 0, 0);
        CheckInitializationFailure(Trigger, 1);
        Check(Attempts, 0, 1);
        Check(Evidence, 0, seed);
        Check(Repair, -seed, 1);
        CheckInitializationFailure(Retry, 3);
        Check(Attempts, 0, 1);
        Check(Evidence, 0, -seed);
        CheckInitializationFailure(Trigger, 1);
        Check(Attempts, 0, 1);
        Check(Evidence, 0, -seed);
        break;
    default:
        throw new ArgumentException(args[0]);
}

Console.WriteLine($"{Environment.Version} {calls} {rows}");
