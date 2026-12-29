using System;
using System.Globalization;
using System.Linq;
using System.Text.RegularExpressions;

if (Environment.Version != new Version(10, 0, 10) || !OperatingSystem.IsWindows())
    return 78;
if (args.Length != 1 || !Regex.IsMatch(args[0], @"\ANCLR_[0-9a-f]{32}_\z") ||
    Environment.GetEnvironmentVariable(args[0] + "READY") != "yes")
    return 77;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
string prefix = args[0];
string key = prefix + "Value";
string unicode = prefix + "名字";
Console.WriteLine($"pid {Environment.ProcessId}");
Console.WriteLine($"process64 {(Environment.Is64BitProcess ? 1 : 0)}");
Console.WriteLine($"os64 {(Environment.Is64BitOperatingSystem ? 1 : 0)}");
Console.WriteLine($"page {Environment.SystemPageSize}");
Console.WriteLine($"newline {Encode(Environment.NewLine)}");
long start = Environment.TickCount64;

static string Encode(string value) => value == null ? "missing" :
    "u" + string.Concat(value.Select(c => ((int)c).ToString("X4")));

static void Check(string label, Func<string> operation)
{
    try { Console.WriteLine($"{label} {operation()}"); }
    catch (ArgumentNullException) { Console.WriteLine($"{label} ArgumentNull"); }
    catch (ArgumentException) { Console.WriteLine($"{label} Argument"); }
}

static void Get(string label, string name) => Check(label,
    () => Encode(Environment.GetEnvironmentVariable(name, EnvironmentVariableTarget.Process)));
static void Set(string label, string name, string value) => Check(label, () =>
{
    Environment.SetEnvironmentVariable(name, value, EnvironmentVariableTarget.Process);
    return "ok";
});

Get("inherited", key);
Get("missing", unicode);
Set("replace", key, "abc=one");
Get("case", prefix + "vALuE");
Set("empty", key, "");
Get("readEmpty", key);
Set("clear", key, null);
Get("cleared", key);
Set("clearAgain", key, null);
Set("unicode", unicode, "A\u0009é🌙  ");
Get("readUnicode", unicode);
Set("long", key, new string('a', 5000) + "尾");
Get("readLong", key);
Set("embedded", key, "head\0tail");
Get("readEmbedded", key);
Set("initialZero", key, "\0tail");
Get("readInitialZero", key);
Set("nulKey", key + "\0more", "prefix");
Get("readNulKey", key + "\0after");
Get("baseKey", key);
Get("nullGet", null);
Set("nullSet", null, "test");
Set("emptyName", "", "test");
Set("badName", key + "=other", "test");
Set("zeroName", "\0", "test");
Get("afterInvalid", key);
Set("removeUnicode", unicode, null);
Get("removedUnicode", unicode);
Console.WriteLine($"clock {(Environment.TickCount64 >= start ? 1 : 0)}");
return 23;
