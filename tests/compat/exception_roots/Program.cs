using System;
using System.Globalization;
using System.Reflection;
using System.Linq;
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var inputs = new[] {0, 1, -1, int.MinValue, int.MaxValue};
foreach (var method in typeof(Held).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int,int>>();
    Console.WriteLine($"Held\t{method.Name}\t" + string.Join("\t", inputs.Select(call)));
}

using (var output = new System.IO.StreamWriter("worker.tsv"))
{
    int owner = Environment.CurrentManagedThreadId;
    void Log(string operation, int result) => output.WriteLine($"{operation}\t{result}");
    void WorkerRun(int x, bool fail)
    {
        int worker = Environment.CurrentManagedThreadId;
        Log("fresh", Worker.Current(-1));
        Log("id", Worker.Id(0) == worker && worker != owner ? 1 : 0);
        Log("set", Worker.Set(x));
        Log("search", Held.Search(x));
        Log("reject", Held.Reject(x));
        Log("value", Worker.Current(-2));
        if (fail)
        {
            try { Worker.Failing(x+1); }
            catch (InvalidOperationException) { Log("exception", Worker.Current(-3)); }
        }
        else Log("clear", Worker.Clear(-4));
    }
    Log("fresh", Worker.Current(-5));
    Log("set", Worker.Set(11));
    foreach (var input in new[] { 33, 45 })
    {
        var thread = new System.Threading.Thread(() => WorkerRun(input, input == 33));
        thread.Start();
        thread.Join();
        Log("owner", Worker.Current(-6));
        Log("search", Held.Search(11));
        Log("id", Worker.Id(0) == owner ? 1 : 0);
    }
    Log("clear", Worker.Clear(-7));
}

var flags = BindingFlags.NonPublic | BindingFlags.Static;
using (var output = new System.IO.StreamWriter("stacks.txt"))
{
    var weak = new WeakReference<int[]>(new int[0]);
    var saved = (System.Runtime.ExceptionServices.ExceptionDispatchInfo)
        typeof(Held).GetMethod("Save", flags).Invoke(null, new object[] { weak, 17 });
    output.WriteLine(saved.SourceException.StackTrace);
    try { typeof(Held).GetMethod("Report", flags).Invoke(null, new object[] { new WeakReference(new int[0]) }); }
    catch (TargetInvocationException failure)
    {
        output.WriteLine(failure.InnerException.StackTrace.Split(Environment.NewLine)[0]);
    }
}
