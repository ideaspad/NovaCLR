#define DEBUG
using System.Buffers.Binary;
using System.Diagnostics;
using System.Globalization;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;

// This process owns its trace list. Never host this reference in the shared
// oracle or execute on an unreviewed runtime. No private runtime state is set.
if (args.Length != 1 || (args[0] != "--preflight" && args[0] != "--isolated-reference"))
    throw new InvalidOperationException("Use the isolated verifier.");
if (!OperatingSystem.IsWindows() || !Environment.Is64BitProcess ||
    Environment.Version.ToString() != "10.0.14" || Debugger.IsAttached)
    throw new PlatformNotSupportedException("unverified runtime or debugger present");
CultureInfo.CurrentCulture = CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
void Check(Assembly assembly, string expected)
{
    if (Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(assembly.Location))) != expected)
        throw new InvalidDataException("unreviewed image " + assembly.GetName().Name);
}
Check(typeof(object).Assembly, "69D56E12535D3A8F2F8F89AC8F97577E6DC788D26F2E7B69BE8FB5F6FF17FF28");
Check(typeof(Trace).Assembly, "248C392F7DF6BD5DE9BE9411DFBBD61FD6AE9EA6F896EB8A9DD6445CB54AF2F2");
Check(typeof(ContractCases).Assembly, "44784215CCC265F9025B5C88866D92D0D69FC196FCBC82EF317F28419B7972EF");

// First check that a synchronous exception escapes through the public
// Debug.WriteLine -> TraceListener.WriteLine chain on this thread.
Trace.Listeners.Clear();
Trace.Listeners.Add(new Probe());
bool stopped = false;
try { Debug.WriteLine("preflight"); }
catch (InvalidOperationException error) when (error.Message == "preflight") { stopped = true; }
finally { Trace.Listeners.Clear(); }
if (!stopped || Debugger.IsAttached) throw new InvalidOperationException("listener not reached");
Console.WriteLine("10.0.14 listener verified");
if (args[0] == "--preflight") return;

var method = typeof(ContractCases).GetMethod(nameof(ContractCases.ListenerFailure))!;
var il = method.GetMethodBody()!.GetILAsByteArray()!;
int offset = il.AsSpan().IndexOf(new byte[] {0x28, 0x12, 0, 0, 0x0a});
if (offset < 0) throw new InvalidDataException("missing call");
int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1));
var target = method.Module.ResolveMethod(token)!;
if (target.DeclaringType != typeof(ContractHelper) || target.Name != "TriggerFailure" ||
    !target.IsPublic || !target.IsStatic)
    throw new InvalidDataException("unexpected target");
var call = method.CreateDelegate<Func<int, int>>();
var values = new List<int>();
foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
{
    if (Debugger.IsAttached) throw new InvalidOperationException("debugger present");
    int value = call(x);
    if (value != (x ^ (x <= 0 ? 17 : 31))) throw new InvalidOperationException("missing provider exception");
    values.Add(value);
}
const string entry = "ContractCases::ListenerFailure";
File.Copy(typeof(ContractCases).Assembly.Location, "ContractRefs.dll");
File.WriteAllText("cases.tsv", $"ContractCases\tListenerFailure\t{string.Join("\t", values)}\n");
File.WriteAllText("sites.tsv", $"{entry}\tIL_{offset:X4}\t28\t{token:X8}\t{entry}\t{method.MetadataToken:X8}\n");
Console.WriteLine("listener propagated 5 failures");

sealed class Probe : TraceListener
{
    public override void Write(string? text) => throw new NotSupportedException();
    public override void WriteLine(string? text) => throw new InvalidOperationException(text);
}
