using System;
using System.ComponentModel.Design;
using System.Linq;
using System.Reflection;

if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();
var type = typeof(StandardCommands);
var fields = type.GetFields(BindingFlags.DeclaredOnly | BindingFlags.Public | BindingFlags.Static)
    .Where(f => f.FieldType == typeof(CommandID)).OrderBy(f => f.Name, StringComparer.Ordinal);
foreach (var field in fields)
{
    if (!field.IsInitOnly) throw new InvalidOperationException(field.Name);
    var command = (CommandID)field.GetValue(null);
    Console.WriteLine($"{field.Name}\t{command.ID}\t{Convert.ToHexString(command.Guid.ToByteArray(true))}");
}
