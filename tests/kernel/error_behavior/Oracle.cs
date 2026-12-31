using System;
using System.Globalization;
using System.Text;
using Faults;

if (Environment.Version.ToString() != "10.0.14" || !OperatingSystem.IsWindows() || !Environment.Is64BitProcess)
    throw new InvalidOperationException("Expected Windows x64 and .NET 10.0.14");

static string Encode(string text, Func<int> measure, Func<int, int> read)
{
    int length = measure();
    if ((text?.Length ?? -1) != length)
        throw new InvalidOperationException("Wrong length");
    if (text == null)
        return "-";
    var units = new StringBuilder();
    for (int i = 0; i < text.Length; ++i)
    {
        if (read(i) != text[i])
            throw new InvalidOperationException("Wrong code unit");
        units.Append(((int)text[i]).ToString("X4", CultureInfo.InvariantCulture));
    }
    return units.ToString();
}

Console.WriteLine($"{Environment.Version}\t{CultureInfo.CurrentCulture.Name}\t{CultureInfo.CurrentUICulture.Name}");
foreach (string value in args)
{
    int input = int.Parse(value, CultureInfo.InvariantCulture);
    int order = Cases.Execute(input);
    Exception error = Cases.Failure ?? throw new InvalidOperationException("No exception");
    if (Cases.Status() != error.HResult)
        throw new InvalidOperationException("Wrong HRESULT");
    string parameter = Encode((error as ArgumentException)?.ParamName, Cases.ParameterLength, Cases.ParameterUnit);
    string message = Encode(error.Message, Cases.MessageLength, Cases.MessageUnit);
    int[] state = new int[35];
    for (int i = 0; i < state.Length; i++)
        state[i] = Cases.Snapshot(i);
    string values = string.Join(",", state);
    int next = Cases.FollowUp(29);
    Console.WriteLine(FormattableString.Invariant(
        $"{input}\t{order}\t{error.GetType().FullName}\t{Cases.TypeCode()}\t{error.HResult}\t{parameter}\t{message}\t{values}\t{next}"));
}
