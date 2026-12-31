using System;
using System.Globalization;
using System.Text;
using Lazy;

if (Environment.Version.ToString() != "10.0.14" || !OperatingSystem.IsWindows() || !Environment.Is64BitProcess)
    throw new InvalidOperationException();

static void Report(FormattableString value)
{
    Console.WriteLine(value.ToString(CultureInfo.InvariantCulture));
}

int input = int.Parse(args[0], CultureInfo.InvariantCulture);
Report($"{Environment.Version}\t{CultureInfo.CurrentCulture.Name}\t{CultureInfo.CurrentUICulture.Name}");
Report($"Begin\t{input}\t{Probe.Begin(input)}");
if (args.Length == 2)
{
    try
    {
        _ = Probe.Original.Message;
    }
    catch (Probe.ReadError) { }
}
for (int n = 0; n < 2; ++n)
{
    int length = Probe.Read();
    Report($"Read\t-\t{length}");
    Report($"State\t-\t{Probe.State()}");
    Report($"Code\t-\t{Probe.Code()}");
    string text = Probe.SavedText;
    if (length != (text?.Length ?? -1))
        throw new InvalidOperationException();
    var hex = new StringBuilder();
    for (int i = 0; i < length; ++i)
    {
#if SNAPSHOT
        int actual = Probe.Unit(i);
        if (actual != text[i])
            throw new InvalidOperationException();
        Report($"Unit\t{i}\t{actual}");
#endif
        hex.Append(((int)text[i]).ToString("X4", CultureInfo.InvariantCulture));
    }
    Report($"Stored\t{n}\t{(text == null ? "-" : hex.ToString())}");
}
Report($"State\t-\t{Probe.State()}");
