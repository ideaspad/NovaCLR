using System.Collections.Concurrent;
using System.Globalization;
using System.Reflection;
using System.Runtime.Loader;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var source = typeof(ThreadVectors).Assembly.Location;
var images = new[]
{
    new AssemblyLoadContext("first").LoadFromAssemblyPath(source),
    new AssemblyLoadContext("second").LoadFromAssemblyPath(source)
};
if (images[0] == images[1]) throw new InvalidDataException("Expected two independent loads");
var entries = images.Select(image => image.GetType("ThreadVectors", true)!
    .GetMethods(BindingFlags.Public | BindingFlags.Static)
    .ToDictionary(m => m.Name, m => m.CreateDelegate<Func<int, int>>())).ToArray();

void Field(Type owner, string name, Type type, string blob, bool local)
{
    var field = owner.GetField(name)!;
    if (field.FieldType != type || !field.IsStatic || field.IsDefined(typeof(ThreadStaticAttribute)) != local ||
        Convert.ToHexString(field.Module.ResolveSignature(field.MetadataToken)) != blob)
        throw new InvalidDataException($"Unexpected {owner}.{name}");
}
Field(typeof(Slot<int, object>), "Items", typeof(object[]), "061D1301", true);
Field(typeof(Slot<string, object>), "Items", typeof(object[]), "061D1301", true);
Field(typeof(Slot<int, int>), "Items", typeof(int[]), "061D1301", true);
Field(typeof(Slot<int, object[]>), "Saved", typeof(object[]), "061301", true);
Field(typeof(Slot<int, object>), "Shared", typeof(object[]), "061D1C", false);

Field(typeof(Mark<int, bool>), "Value", typeof(bool), "061301", false);
Field(typeof(Mark<string, char>), "Value", typeof(char), "061301", false);
Field(typeof(Mark<int, bool>), "Frozen", typeof(bool), "061301", false);
Field(typeof(Mark<int, char>), "Frozen", typeof(char), "061301", false);

using var trace = new StreamWriter("vectors.txt");
int rows = 0;
void Check(int phase, int image, string name, int x, int? expected)
{
    int? value;
    try { value = entries[image][name](x); }
    catch (DivideByZeroException) when (expected == null) { value = null; }
    if (value != expected)
        throw new InvalidDataException($"Phase {phase} image {image} {name}({x}) expected {expected}, got {value}");
    trace.WriteLine($"{phase} {image} {name} {x} {value ?? 0} {(value.HasValue ? 0 : 6)}");
    ++rows;
}

int Score(int x) => 111 * x + 12 + ((x & 1) == 0 ? 4 : 3);
for (int i = 0; i < 2; ++i)
{
    int x = i + 2;
    Check(0, i, "Shared", 0, 0);
    Check(0, i, "Scalar", 0, 0);
    Check(0, i, "Read", 0, -1);
    Check(0, i, "Read", 1, -1);
    Check(0, i, "Imported", 0, -1);
    Check(0, i, "Words", 0, -1);
    Check(0, i, "Put", x, Score(x));
    Check(0, i, "Words", 8 + i, 8 + i);
    Check(0, i, "Scalar", x, 101 * x);
    Check(0, i, "Shared", 20 + i, 20 + i);
    Check(0, i, "Export", x, Score(x));
    Check(0, i, "Import", 0, Score(x));
    Check(0, i, "Read", x, Score(x));
    Check(0, i, "Imported", 0, Score(x));
    Check(0, i, "Import", 0, -1);
}

// Keep two images live and borrow the same fields twice across a call.
Check(0, 0, "UpdateMark", -2, 131070);
Check(0, 1, "ReadMark", 0, 0);
Check(0, 1, "UpdateMark", 65537, 65537);
Check(0, 0, "ReadMark", 1, 0);
Check(0, 0, "UpdateMark", 4, 2);
Check(0, 1, "UpdateMark", 3, 4);
Check(0, 1, "SetMark", -1, 131071);
Check(0, 0, "SetMark", 65535, 65535);
Check(0, 0, "ReadMark", 0, 65535);
Check(0, 1, "ReadMark", 0, 131071);
Check(0, 0, "FrozenMark", 0, 4);
Check(0, 1, "FrozenMark", 0, 4);
Check(0, 0, "ReadMark", 1, 0);
Check(0, 1, "ReadMark", 1, 4);

Check(0, 0, "BumpBytes", 255, -745);
Check(0, 1, "BumpBytes", 1, 1001);
Check(0, 0, "BumpBytes", 2, 1001);
Check(0, 1, "BumpBytes", 127, -127872);
Check(0, 0, "BumpBytes", -129, -127872);
Check(0, 1, "BumpBytes", 127, -745);
Check(0, 0, "PutWords", 65535, 55535);
Check(0, 1, "BumpWords", 32768, -327647232);
Check(0, 0, "BumpWords", 32768, 327702767);
Check(0, 1, "BumpWords", 32767, 55535);
Check(0, 0, "PutWords", -32768, -327647232);
Check(0, 1, "BumpWords", 1, 0);

using (var first = new Worker())
{
    first.Run(() =>
    {
        for (int i = 0; i < 2; ++i)
        {
            Check(1, i, "Read", 0, -1);
            Check(1, i, "Read", 1, -1);
            Check(1, i, "Words", 0, -1);
            Check(1, i, "Scalar", 0, 0);
            Check(1, i, "Scalar", 11 + i, 101 * (11 + i));
            Check(1, i, "Shared", 2, 22 + i);
            Check(1, i, "Put", 11 + i, Score(11 + i));
        }
        Check(1, 0, "Export", 1, Score(11));
    });
    Check(2, 0, "Import", 0, Score(11));
    for (int i = 0; i < 2; ++i)
    {
        Check(2, i, "Read", 2 + i, Score(2 + i));
        Check(2, i, "Scalar", 0, 101 * (2 + i));
    }
    using (var second = new Worker())
    {
        second.Run(() =>
        {
            for (int i = 0; i < 2; ++i)
            {
                Check(3, i, "Shared", 3, 25 + i);
                Check(3, i, "Scalar", 0, 0);
                Check(3, i, "Read", 1, -1);
            }
            Check(3, 0, "Fault", 41, null);
            Check(3, 1, "Put", 23, Score(23));
            Check(3, 1, "Export", 1, Score(23));
        });
    }
    first.Run(() =>
    {
        for (int i = 0; i < 2; ++i)
        {
            Check(4, i, "Shared", 0, 25 + i);
            Check(4, i, "Read", 11 + i, Score(11 + i));
            Check(4, i, "Scalar", 0, 101 * (11 + i));
        }
        Check(4, 1, "Import", 0, Score(23));
    });
}
for (int i = 0; i < 2; ++i)
{
    Check(5, i, "Shared", 0, 25 + i);
    Check(5, i, "Imported", 0, i == 0 ? Score(11) : -1);
    Check(5, i, "Read", 2 + i, Score(2 + i));
}
Check(6, 0, "Import", 0, -1);
Check(6, 1, "Import", 0, -1);

for (int k = 0; k < 16; ++k)
{
    using var worker = new Worker();
    worker.Run(() =>
    {
        int phase = 7 + k;
        for (int i = 0; i < 2; ++i)
        {
            int x = 42 + 2 * k + i;
            Check(phase, i, "Read", x, -1);
            Check(phase, i, "Imported", 0, -1);
            Check(phase, i, "Words", 0, -1);
            Check(phase, i, "Scalar", 0, 0);
            Check(phase, i, "Scalar", x, 101 * x);
            Check(phase, i, "Words", x, x);
            Check(phase, i, "Put", x, Score(x));
            Check(phase, i, "Shared", 1, 26 + i + k);
        }
    });
}
Check(23, 0, "Read", 2, Score(2));
Check(23, 0, "Put", -2, -1);
Check(23, 0, "Words", -1, -1);
Check(23, 0, "Scalar", 0, 202);
Check(23, 1, "Read", 3, Score(3));
Check(23, 1, "Words", 0, 9);
Check(23, 0, "Shared", 0, 41);
Check(23, 1, "Shared", 0, 42);
Check(24, 1, "Put", -1, -1);
Check(24, 1, "Words", -1, -1);
Check(24, 1, "Read", 0, -1);
Check(24, 1, "Scalar", 0, 303);
Console.WriteLine(Environment.Version);
Console.WriteLine($"VectorStatics images=2 phases=25 workers=18 rows={rows} faults=1");

sealed class Worker : IDisposable
{
    private readonly BlockingCollection<Action> queue = new();
    private readonly Thread thread;

    public Worker()
    {
        thread = new Thread(() =>
        {
            foreach (var action in queue.GetConsumingEnumerable()) action();
        });
        thread.Start();
    }

    public void Run(Action work)
    {
        var done = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        queue.Add(() =>
        {
            try
            {
                work();
                done.SetResult();
            }
            catch (Exception error)
            {
                done.SetException(error);
            }
        });
        done.Task.GetAwaiter().GetResult();
    }

    public void Dispose()
    {
        queue.CompleteAdding();
        thread.Join();
        queue.Dispose();
    }
}
