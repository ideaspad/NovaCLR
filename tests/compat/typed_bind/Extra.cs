using System;
using System.Linq;
using System.Numerics;

public static class AdditionalCalls
{
    public static unsafe void NullPointer(void* value) => ArgumentNullException.ThrowIfNull(value);
    public static int First(int[] a) => a.First();
    public static int Last(int[] a) => a.Last();
    public static int SingleElement(int[] a) => a.Single();
    public static int Count(int[] a) => a.Count();
    public static int Any(int[] a) => a.Any() ? 1 : 0;
    public static int Sum(int[] a) => a.Sum();
    public static int FirstOrDefault(int[] a) => a.FirstOrDefault();
    public static int LastOrDefault(int[] a) => a.LastOrDefault();
    public static int SingleOrDefault(int[] a) => a.SingleOrDefault();
    public static bool WithPredicate(int[] a) => a.Any(null!);
    public static int WithFallback(int[] a) => a.FirstOrDefault(42);
    public static int LastFallback(int[] a, int fallback) => a.LastOrDefault(fallback);
    public static int SingleFallback(int[] a, int fallback) => a.SingleOrDefault(fallback);
    public static int Member(int[] a, int value) => Enumerable.Contains(a, value) ? 1 : 0;
    public static int Element(int[] a, int index) => a.ElementAt(index);
    public static int ElementOrDefault(int[] a, int index) => a.ElementAtOrDefault(index);
    public static int Minimum(int[] a) => a.Min();
    public static int Maximum(int[] a) => a.Max();
    public static int GenericMin(int[] a) => Enumerable.Min<int>(a);
    public static int GenericMax(int[] a) => Enumerable.Max<int>(a);
    public static int UnknownIndex(int[] a) => a.ElementAt(default(Index));
    public static int UnknownIndexOrDefault(int[] a) => a.ElementAtOrDefault(default(Index));
    public static bool WithComparer(int[] a) => Enumerable.Contains(a, 1, null);
    public static int MinWithComparer(int[] a) => Enumerable.Min<int>(a, comparer: null);
    public static int MaxWithSelector(int[] a) => Enumerable.Max<int>(a, (Func<int, int>)null!);
    public static int PredicateDefault(int[] a) => a.FirstOrDefault(predicate: null!);
    public static long LongCount(int[] a) => a.LongCount();
    public static long LongSum(long[] a) => a.Sum();
    public static int IsLeap(int year) => DateTime.IsLeapYear(year) ? 1 : 0;
    public static int Days(int year, int month) => DateTime.DaysInMonth(year, month);
    public static int Weeks(int year) => System.Globalization.ISOWeek.GetWeeksInYear(year);
    public static int Length(string text) => text.Length;
    public static int CharAt(string text, int i) => text[i];
    public static bool Equal(string a, string b) => a == b;
    public static bool Different(string a, string b) => a != b;
    public static string Join(string a, string b) => string.Concat(a, b);
    public static string Tail(string a, int start) => a.Substring(start);
    public static string Part(string a, int start, int count) => a.Substring(start, count);
    public static bool Empty(string? a) => string.IsNullOrEmpty(a);
    public static bool White(string? a) => string.IsNullOrWhiteSpace(a);
    public static bool Same(string a, string b) => string.Equals(a, b);
    public static int Find(string a, char value) => a.IndexOf(value);
    public static int FindFrom(string a, char value, int start) => a.IndexOf(value, start);
    public static int FindRange(string a, char value, int start, int count) => a.IndexOf(value, start, count);
    public static int FindLast(string a, char value) => a.LastIndexOf(value);
    public static int FindLastFrom(string a, char value, int start) => a.LastIndexOf(value, start);
    public static int FindLastRange(string a, char value, int start, int count) => a.LastIndexOf(value, start, count);
    public static int WrongCharSearch(string a, char value) => a.IndexOf(value, StringComparison.OrdinalIgnoreCase);
    public static int LastSearch(string a, string value) => a.LastIndexOf(value, StringComparison.Ordinal);
    public static int LastSearchFrom(string a, string value, int start) =>
        a.LastIndexOf(value, start, StringComparison.Ordinal);
    public static int LastSearchRange(string a, string value, int start, int count) =>
        a.LastIndexOf(value, start, count, StringComparison.Ordinal);
    public static int WrongLastSearch(string a, string value) => a.LastIndexOf(value);
    public static int WrongFind(string a, string value) => a.IndexOf(value);
    public static int CompareWhole(string a, string b) => string.CompareOrdinal(a, b);
    public static int ComparePart(string a, string b) => string.CompareOrdinal(a, 1, b, 2, 3);
    public static int CompareExplicit(string a, string b) => string.Compare(a, b, StringComparison.Ordinal);
    public static int CompareRange(string a, string b) => string.Compare(a, 1, b, 2, 3, StringComparison.Ordinal);
    public static int CompareCulture(string a, string b) => string.Compare(a, b);
    public static int CompareIgnoreCase(string a, string b) => string.Compare(a, b, true);
    public static int CompareCurrent(string a, string b) => a.CompareTo(b);
    public static int Locate(string a, string b) => a.IndexOf(b, StringComparison.Ordinal);
    public static int LocateFrom(string a, string b) => a.IndexOf(b, 1, StringComparison.Ordinal);
    public static int LocateRange(string a, string b) => a.IndexOf(b, 1, 2, StringComparison.Ordinal);
    public static int LocateCulture(string a, string b) => a.IndexOf(b, 1, 2);
    public static bool InstanceSame(string a, string b) => a.Equals(b);
    public static string Join3(string a, string b, string c) => string.Concat(a, b, c);
    public static string Join4(string a, string b, string c, string d) => string.Concat(a, b, c, d);
    public static string AsString(string a) => a.ToString();
    public static bool Prefix(string a, string b) => a.StartsWith(b, StringComparison.Ordinal);
    public static bool Suffix(string a, string b) => a.EndsWith(b, StringComparison.Ordinal);
    public static bool PrefixChar(string a, char b) => a.StartsWith(b);
    public static bool SuffixChar(string a, char b) => a.EndsWith(b);
    public static bool HasText(string a, string b) => a.Contains(b);
    public static bool HasChar(string a, char b) => a.Contains(b);
    public static string Change(string a, string b, string c) => a.Replace(b, c);
    public static string ChangeChar(string a, char b, char c) => a.Replace(b, c);
    public static string RemoveTail(string a, int start) => a.Remove(start);
    public static string RemoveRange(string a, int start, int count) => a.Remove(start, count);
    public static string Insert(string a, int index, string b) => a.Insert(index, b);
    public static string Left(string a, int n) => a.PadLeft(n);
    public static string Right(string a, int n) => a.PadRight(n);
    public static string LeftChar(string a, int n, char c) => a.PadLeft(n, c);
    public static string RightChar(string a, int n, char c) => a.PadRight(n, c);
    public static string Trim(string a) => a.Trim();
    public static string TrimFromStart(string a) => a.TrimStart();
    public static string TrimFromEnd(string a) => a.TrimEnd();
    public static string TrimChar(string a, char c) => a.Trim(c);
    public static string TrimStartChar(string a, char c) => a.TrimStart(c);
    public static string TrimEndChar(string a, char c) => a.TrimEnd(c);
    public static string TrimCharacters(string a) => a.Trim((char[]?)null);
    public static bool CulturePrefix(string a, string b) => a.StartsWith(b);
    public static bool HasComparison(string a, string b) => a.Contains(b, StringComparison.Ordinal);
    public static bool HasCharComparison(string a, char b) => a.Contains(b, StringComparison.Ordinal);
    public static bool SameComparison(string a, string b) => a.Equals(b, StringComparison.Ordinal);
    public static bool StaticComparison(string a, string b) => string.Equals(a, b, StringComparison.Ordinal);
    public static bool CultureSuffix(string a, string b) => a.EndsWith(b);
    public static object? Target(Action a) => a.Target;
    public static bool Single(Action a) => a.HasSingleTarget;
    public static bool DelegateObjectEqual(Action a, object other) => a.Equals(other);
    public static Delegate? RemoveMany(Action? a, Action? b) => Delegate.RemoveAll(a, b);
    public static Delegate? Recombine(Action a) => Delegate.Combine(a.GetInvocationList());
    public static object CloneDelegate(Action a) => a.Clone();
    public static void Arrays(int[] a, int[] b, int n)
    {
        Array.Copy(a, b, n);
        Array.Copy(a, 0, b, 1, n);
        Array.Clear(a);
        Array.Clear(b, 0, n);
        Array.Reverse(a);
        Array.Reverse(b, 0, n);
        Array.Reverse((Array)a);
        Array.Reverse((Array)b, 0, n);
        Array.Fill(a, n);
        Array.Fill(b, 0, 1, n);
    }
    public static int[] EmptyArray() => Array.Empty<int>();
    public static int LocateArray(int[] a, int n) =>
        Array.IndexOf(a, n) + Array.IndexOf(a, n, 0) + Array.IndexOf(a, n, 0, 1);
    public static int LastArray(int[] a, int n) =>
        Array.LastIndexOf(a, n) + Array.LastIndexOf(a, n, 0) + Array.LastIndexOf(a, n, 0, 1);
    public static int ObjectIndex(int[] a, int n) => Array.IndexOf((Array)a, n);
    public static void SortArrays(int[] keys, int[] values)
    {
        Array.Sort<int>(keys);
        Array.Sort<int, int>(keys, values);
    }
    public static void SortViews(Span<int> keys, Span<int> values)
    {
        MemoryExtensions.Sort<int>(keys);
        MemoryExtensions.Sort<int, int>(keys, values);
    }
    public static object TupleOne(int n) => Tuple.Create(n);
    public static object TuplePair(int n) => Tuple.Create(n, n);
    public static object TupleEight(int n) => Tuple.Create(n, n, n, n, n, n, n, n);
    public static void LongCopy(int[] a, int[] b, long n) => Array.Copy(a, b, n);
    public static Exception[] ConstructibleExceptions() => new Exception[]
    {
        new Exception(), new SystemException(), new ArithmeticException(), new DivideByZeroException(),
        new OverflowException(), new IndexOutOfRangeException(), new NullReferenceException(),
        new InvalidCastException(), new ArrayTypeMismatchException(), new ArgumentException(),
        new ArgumentNullException(), new ArgumentOutOfRangeException(), new InvalidOperationException(),
        new NotSupportedException(), new FormatException(), new TypeLoadException(),
        new EntryPointNotFoundException(), new System.Runtime.AmbiguousImplementationException()
    };
    public static bool InitializationFailure(Exception e) => e is TypeInitializationException;
    public static Exception WithMessage() => new Exception("message");
    public static Exception WithCause(Exception inner) => new Exception("message", inner);
    public static Exception WithDerivedCause(Exception inner) => new InvalidOperationException("message", inner);
    public static Exception[] Components(Exception inner) => new Exception[]
    {
        new System.ComponentModel.InvalidAsynchronousStateException(),
        new System.ComponentModel.InvalidAsynchronousStateException("message"),
        new System.ComponentModel.InvalidAsynchronousStateException("message", inner),
        new System.ComponentModel.InvalidEnumArgumentException(),
        new System.ComponentModel.InvalidEnumArgumentException("message"),
        new System.ComponentModel.InvalidEnumArgumentException("message", inner),
        new System.ComponentModel.WarningException(),
        new System.ComponentModel.WarningException("message"),
        new System.ComponentModel.WarningException("message", inner)
    };
    public static Exception ParameterName() => new ArgumentNullException("parameter");
    public static Exception MessageAndName() => new ArgumentException("message", "parameter");
    public static string ExceptionText(Exception e) => e.Message;
    public static Exception? Inner(Exception e) => e.InnerException;
    public static Exception BaseException(Exception e) => e.GetBaseException();
    public static int ResultCode(Exception e) => e.HResult;
    public static object NewObject() => new object();
    public static bool SameReference(object a, object b) => object.ReferenceEquals(a, b);
    public static unsafe bool ReferencePointer(object a, object b)
    {
        delegate* managed<object, object, bool> same = &object.ReferenceEquals;
        return same(a, b);
    }
    public static bool SameObject(object a, object b) => object.Equals(a, b);
    public static bool InstanceEquals(object a, object b) => a.Equals(b);
    public static object? FromReference(ref int x) => TypedReference.ToObject(__makeref(x));
    public static object ReferenceType(ref int x) => TypedReference.GetTargetType(__makeref(x));
    public static object? FromHandle(ref int x) =>
        Type.GetTypeFromHandle(TypedReference.TargetTypeToken(__makeref(x)));
    public static void SetReference(ref int x, object value) => TypedReference.SetTypedReference(__makeref(x), value);
    public static int ReferenceHash(ref int x) => __makeref(x).GetHashCode();
    public static bool ReferenceEqualsObject(ref int x, object? value) => __makeref(x).Equals(value);
    public static bool DelegateSame(Action? a, Action? b) => a == b;
    public static bool DelegateDifferent(Action? a, Action? b) => a != b;
    public static bool Writable(int[] values, int i, int n)
    {
        Span<int> first = new Span<int>(values).Slice(i);
        Span<int> rest = new Span<int>(values, i, n).Slice(0, n);
        return first.IsEmpty && rest.IsEmpty;
    }
    public static bool ReadOnly(int[] values, int i, int n)
    {
        ReadOnlySpan<int> first = new ReadOnlySpan<int>(values).Slice(i);
        ReadOnlySpan<int> rest = new ReadOnlySpan<int>(values, i, n).Slice(0, n);
        return first.IsEmpty && rest.IsEmpty;
    }
    private static T StructValue<T>(T item) where T : struct => item;
    public static int Specialized(int value) => StructValue(value);
    public static int Dispatch(IValue left, AbstractValue right) => left.Read(1) + right.Read(2);
    public static int Lengths(Span<int> a, ReadOnlySpan<int> b) => a.Length + b.Length;
    public static int StackLengths(int n)
    {
        Span<int> first = stackalloc int[n];
        ReadOnlySpan<int> second = stackalloc int[n];
        return first.Length + second.Length;
    }
    public static unsafe int DirectReadOnly(int n)
    {
        int* values = stackalloc int[n];
        return new ReadOnlySpan<int>(values, n).Length;
    }
    public static int Bits(uint x) => BitOperations.PopCount(x);
    public static double Unsupported(double x) => Math.Abs(x);
    public static int WrongElement(Span<sbyte> bytes) => bytes.Length;
    public static int WrongArgument(Action<double> action)
    {
        action(10);
        return 0;
    }
}

public interface IValue
{
    int Read(int i);
    int DefaultRead(int i) => Read(i);
}

public abstract class AbstractValue
{
    public abstract int Read(int i);
}

public abstract class LocalFailure : Exception
{
    protected LocalFailure() { }
}
public sealed class LeafFailure : LocalFailure { }
internal sealed class InternalFailure : InvalidOperationException
{
    internal InternalFailure() { }
}
public sealed class PrivateFailure : Exception
{
    private PrivateFailure() { }
    public static PrivateFailure Create() => new PrivateFailure();
    private static PrivateFailure GenericFactory<T>() => new PrivateFailure();
    public static PrivateFailure CreateFromString() => GenericFactory<string>();
}
public static class FailureOwner
{
    private sealed class NestedFailure : Exception { }
    public static Exception NestedFactory() => new NestedFailure();
    private static Exception GenericNestedFactory<T>() => new NestedFailure();
    public static Exception NestedFromString() => GenericNestedFactory<string>();
}
public sealed class FieldFailure : Exception
{
    public int DataValue;
}
public sealed class InitializerFailure : Exception
{
    static InitializerFailure() { }
}
public sealed class SideEffectFailure : Exception
{
    public SideEffectFailure() { Record(); }
    private static void Record() { }
}
public sealed class ParameterFailure : Exception
{
    public ParameterFailure(int value) { }
}
public class CopySource
{
    public object Copy() => MemberwiseClone();
}

public struct Pair
{
    public Pair(int x, int y) { X = x; Y = y; }
    public int X;
    public int Y;
    public int Sum() => X + Y;
}

// Supplies a real #Strings entry for the dotted-name TypeRef rejection.
namespace Runtime.AmbiguousImplementationException
{
    public class ScopeMarker { }
}
