using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Runtime.InteropServices;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.Error.WriteLine($"{RuntimeInformation.FrameworkDescription} {RuntimeInformation.ProcessArchitecture}");
List<int> list = new();
Dictionary<int, int> map = new();
var li = list.GetEnumerator();
var di = map.GetEnumerator();

while (Console.ReadLine() is string line)
{
    var fields = line.Split(' ');
    string op = fields[0];
    int x = int.Parse(fields[1]), y = int.Parse(fields[2]);
    string result;
    try
    {
        result = Apply(op, x, y);
    }
    catch (Exception ex) when (ex is ArgumentException or InvalidOperationException or KeyNotFoundException)
    {
        result = $"{ex.GetType().FullName}/{(ex as ArgumentException)?.ParamName}";
    }
    if (op[0] == 'L')
    {
        Console.WriteLine($"{result}\t{list.Count}\t{list.Capacity}\t{li.Current}\t[{string.Join(',', list)}]");
    }
    else
    {
        string contents = string.Join(',', map.Select(pair => $"{pair.Key}:{pair.Value}"));
        Console.WriteLine($"{result}\t{map.Count}\t{map.EnsureCapacity(0)}\t{di.Current.Key}:{di.Current.Value}\t[{contents}]");
    }
}

string Apply(string op, int x, int y)
{
    switch (op)
    {
        case "Lnew": list = new List<int>(x); li = list.GetEnumerator(); break;
        case "Ladd": list.Add(x); break;
        case "Lget": return list[x].ToString();
        case "Lset": list[x] = y; break;
        case "Linsert": list.Insert(x, y); break;
        case "Lremove": return list.Remove(x).ToString();
        case "Lerase": list.RemoveAt(x); break;
        case "Lrange": list.RemoveRange(x, y); break;
        case "Lreverse": list.Reverse(x, y); break;
        case "Ltrim": list.TrimExcess(); break;
        case "Lindex": return list.IndexOf(x).ToString();
        case "Lclear": list.Clear(); break;
        case "Lcapacity": list.Capacity = x; break;
        case "Lensure": return list.EnsureCapacity(x).ToString();
        case "Lstart": li = list.GetEnumerator(); break;
        case "Lnext": return li.MoveNext().ToString();
        case "Dnew": map = new Dictionary<int, int>(x); di = map.GetEnumerator(); break;
        case "Dadd": map.Add(x, y); break;
        case "Dget": return map[x].ToString();
        case "Dset": map[x] = y; break;
        case "Dtryadd": return map.TryAdd(x, y).ToString();
        case "Dlookup": return $"{map.TryGetValue(x, out int found)}:{found}";
        case "Dremove": return $"{map.Remove(x, out int removed)}:{removed}";
        case "Dclear": map.Clear(); break;
        case "Densure": return map.EnsureCapacity(x).ToString();
        case "Dtrim": map.TrimExcess(x); break;
        case "Dstart": di = map.GetEnumerator(); break;
        case "Dnext": return di.MoveNext().ToString();
        default: throw new FormatException(op);
    }
    return "OK";
}
