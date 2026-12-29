using System.Collections;
using System.Globalization;
using System.Runtime.InteropServices;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.Error.WriteLine($"{RuntimeInformation.FrameworkDescription} {RuntimeInformation.ProcessArchitecture}");
while (Console.ReadLine() is string line)
{
    var fields = line.Split(' ');
    var trace = new Trace(fields[1], int.Parse(fields[2]));
    var items = fields[7] == "_" ? new List<int>() : fields[7].Split(',').Select(int.Parse).ToList();
    string terminal = fields.Length >= 9 ? fields[8] : "foreach";
    int argument = fields.Length >= 10 ? int.Parse(fields[9]) : -777;
    int stop = int.Parse(fields[3]), repeats = int.Parse(fields[4]), bias = int.Parse(fields[5]);
    bool Match(int x)
    {
        trace.Emit("test", x);
        return x > bias;
    }
    try
    {
        trace.Emit("build");
        IEnumerable<int> query = fields[0] switch
        {
            "list" => items,
            "array" => items.ToArray(),
            "indexed" => new Indexed(items.ToArray(), trace),
            "tracked" => new Tracked(items, trace),
            "null" => null!,
            _ => throw new InvalidDataException()
        };
        int[] otherValues = fields.Length < 11 || fields[10] == "_"
            ? [] : fields[10].Split(',').Select(int.Parse).ToArray();
        IEnumerable<int> other = fields.Length < 12 ? otherValues : fields[11] switch
        {
            "array" => otherValues,
            "indexed" => new Indexed(otherValues, trace, "right."),
            "tracked" => new Tracked(otherValues.ToList(), trace, "right."),
            "list" => otherValues.ToList(),
            _ => throw new InvalidDataException()
        };
        foreach (string op in fields[6].Split(','))
        {
            query = op switch
            {
                "_" => query,
                "D" => query.Distinct(),
                "U" => query.Union(other),
                "I" => query.Intersect(other),
                "E" => query.Except(other),
                "W" => query.Where(x => { trace.Emit("where", x); return (x + bias) % 2 == 0; }),
                "P" => query.Where(x => { trace.Emit("where", x); return x > bias; }),
                "S" => query.Select(x => { trace.Emit("select", x); return x * 2 + bias; }),
                "A" => query.Select(x => { trace.Emit("select", x); return x - bias; }),
                "NW" => query.Where((Func<int, bool>)null!),
                "NS" => query.Select((Func<int, int>)null!),
                _ when op[0] == 'T' => query.Take(int.Parse(op[1..])),
                _ when op[0] == 'K' => query.Skip(int.Parse(op[1..])),
                _ => throw new InvalidDataException()
            };
        }
        trace.Emit("built");
        for (int pass = 0; pass < repeats; ++pass)
        {
            ++bias;
            if (fields[1] == "append")
                items.Add(bias + 37);
            trace.Emit("start", pass);
            if (terminal == "LongCount")
            {
                trace.Events.Add($"result:{query.LongCount()}");
                continue;
            }
            if (terminal == "Average")
            {
                trace.Events.Add($"result:{BitConverter.DoubleToInt64Bits(query.Average())}");
                continue;
            }
            if (terminal == "TryCount")
            {
                bool known = query.TryGetNonEnumeratedCount(out int count);
                trace.Events.Add($"result:{(known ? 1 : 0)}:{count}");
                continue;
            }
            if (terminal == "ToArray")
            {
                int[] result = query.ToArray();
                trace.Events.Add($"result:[{string.Join(',', result)}]");
                if (result.Length != 0)
                    result[0] = ~result[0];
                continue;
            }
            if (terminal != "foreach")
            {
                int result = terminal switch
                {
                    "First" => query.First(),
                    "FirstP" => query.First(Match),
                    "FirstOrDefault" => query.FirstOrDefault(),
                    "FirstOr" => query.FirstOrDefault(argument),
                    "FirstOrP" => query.FirstOrDefault(Match, -777),
                    "Last" => query.Last(),
                    "LastOrDefault" => query.LastOrDefault(),
                    "LastOr" => query.LastOrDefault(argument),
                    "Single" => query.Single(),
                    "SingleP" => query.Single(Match),
                    "SingleOr" => query.SingleOrDefault(argument),
                    "SingleOrDefault" => query.SingleOrDefault(),
                    "SingleOrP" => query.SingleOrDefault(Match, -777),
                    "Any" => query.Any() ? 1 : 0,
                    "AnyP" => query.Any(Match) ? 1 : 0,
                    "All" => query.All(Match) ? 1 : 0,
                    "Count" => query.Count(),
                    "CountP" => query.Count(Match),
                    "Sum" => query.Sum(),
                    "Contains" => query.Contains(argument) ? 1 : 0,
                    "ElementAt" => query.ElementAt(argument),
                    "ElementAtOrDefault" => query.ElementAtOrDefault(argument),
                    "Min" => query.Min(),
                    "Max" => query.Max(),
                    "SequenceEqual" => query.SequenceEqual(other) ? 1 : 0,
                    "NullAll" => query.All(null!) ? 1 : 0,
                    "NullCount" => query.Count(null!),
                    _ => throw new InvalidDataException()
                };
                trace.Emit("result", result);
                continue;
            }
            int seen = 0;
            foreach (int value in query)
            {
                trace.Emit("yield", value);
                if (fields[1] == "mutate" && seen == 0)
                    items.Add(75);
                if (++seen == stop)
                    break;
            }
            trace.Emit("done", seen);
        }
    }
    catch (Exception ex) when (ex is ArgumentNullException or ArgumentOutOfRangeException
                               or IndexOutOfRangeException or InvalidOperationException
                               or FormatException or ApplicationException or OverflowException)
    {
        trace.Events.Add($"error:{ex.GetType().FullName}/{(ex as ArgumentException)?.ParamName}");
    }
    Console.WriteLine(string.Join('\t', trace.Events));
}

// Same values as an array, with observable read-only indexer accesses.
sealed class Indexed(int[] data, Trace trace, string prefix = "") : IList<int>, IReadOnlyList<int>
{
    public int Count => data.Length;
    public bool IsReadOnly => true;
    public int this[int index]
    {
        get
        {
            int item = ((IList<int>)data)[index];
            trace.Emit(prefix + "index", index);
            return item;
        }
        set => throw new NotSupportedException();
    }
    private sealed class Cursor(Indexed list) : IEnumerator<int>
    {
        private int position = -1;
        public bool MoveNext() => ++position < list.Count;
        public int Current => list[position];
        object IEnumerator.Current => Current;
        public void Reset() => position = -1;
        public void Dispose() { }
    }
    public IEnumerator<int> GetEnumerator() => new Cursor(this);
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public int IndexOf(int item)
    {
        for (int i = 0; i < Count; ++i)
            if (this[i] == item)
                return i;
        return -1;
    }
    public bool Contains(int item) => IndexOf(item) >= 0;
    public void CopyTo(int[] array, int offset)
    {
        for (int i = 0; i < Count; ++i)
            array[offset + i] = this[i];
    }
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public void Insert(int index, int item) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public void RemoveAt(int index) => throw new NotSupportedException();
}

sealed class Trace(string fault, int ordinal)
{
    public readonly List<string> Events = [];
    private int hits;
    public void Emit(string name, int? value = null)
    {
        Events.Add(value.HasValue ? $"{name}:{value}" : name);
        if ((fault == "both" || fault == "dispose") && name == "dispose")
            throw new ApplicationException();
        if ((name == fault || (fault == "both" && name == "yield")) && ++hits == ordinal)
            throw new FormatException();
    }
}

sealed class Tracked(List<int> data, Trace trace, string prefix = "") : IEnumerable<int>
{
    public IEnumerator<int> GetEnumerator()
    {
        trace.Emit(prefix + "open");
        return new Cursor(data, trace, prefix);
    }

    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();

    private sealed class Cursor(List<int> list, Trace log, string side) : IEnumerator<int>
    {
        private List<int>.Enumerator inner = list.GetEnumerator();
        public int Current
        {
            get
            {
                int value = inner.Current;
                log.Emit(side + "read", value);
                return value;
            }
        }
        object IEnumerator.Current => Current;
        public bool MoveNext()
        {
            log.Emit(side + "next");
            return inner.MoveNext();
        }
        public void Reset() => throw new NotSupportedException();
        public void Dispose()
        {
            inner.Dispose();
            log.Emit(side + "dispose");
        }
    }
}
