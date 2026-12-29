using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text;

public interface IMarker { }
public class Base : IMarker { }
public sealed class Child : Base { }
public sealed class Box<T> { public T Value; }
public enum Flag { A, B }
public struct ValueExample { public int Value; }
public sealed class Shadow { public new Type GetType() => typeof(string); }
public sealed class ShadowInt { public new int GetType() => 77; }
public class LocalEx : ArgumentException { public LocalEx() : base() { } }

public static class Entry
{
    // --- 1. System.Type.GetType() instance 06000A84 (call 0x28 and callvirt 0x6F) ---
    public static int TypeInstEq(int x) => typeof(int).GetType() == typeof(string).GetType() ? 1 : 0;
    public static int TypeInstLocal(int x) => typeof(Child).GetType() == typeof(object).GetType() ? 1 : 0;
    public static int TypeInstArray(int x) => typeof(int[]).GetType() == typeof(List<int>).GetType() ? 1 : 0;
    public static int TypeInstCallvirt(int x)
    {
        Type t = x < 0 ? typeof(int) : typeof(Child);
        return t.GetType() == typeof(object).GetType() ? 1 : 0;
    }
    public static int TypeInstNotSelf(int x) => typeof(int).GetType() == typeof(int) ? 1 : 0;
    public static int TypeInstNotType(int x) => typeof(int).GetType() == typeof(Type) ? 1 : 0;
    public static int TypeInstOfType(int x) => typeof(Type).GetType() == typeof(int).GetType() ? 1 : 0;
    public static int TypeInstIdempotent(int x) => typeof(int).GetType().GetType() == typeof(int).GetType() ? 1 : 0;
    public static int TypeInstObjectAgree(int x) => ((object)typeof(int)).GetType() == typeof(int).GetType() ? 1 : 0;
    public static int TypeObjAlone(int x) => ((object)typeof(int)).GetType() == ((object)typeof(string)).GetType() ? 1 : 0;
    public static int TypeInstObjectCallvirt(int x)
    {
        Type t = x < 0 ? typeof(string) : typeof(Child);
        return ((object)t).GetType() == t.GetType() ? 1 : 0;
    }
    public static int TypeInstNullCallvirt(int x)
    {
        Type t = null;
        try { return t.GetType() == typeof(object) ? 1 : 0; }
        catch (NullReferenceException) { return -11; }
    }
    public static int TypeInstNullObject(int x)
    {
        Type t = null;
        try { return ((object)t).GetType() == typeof(object) ? 1 : 0; }
        catch (NullReferenceException) { return -12; }
    }
    public static int TypeInstNullThenRecover(int x)
    {
        int caught = 0;
        Type t = null;
        try { _ = t.GetType(); }
        catch (NullReferenceException) { caught = 10; }
        Type ok = x < 0 ? typeof(int) : typeof(string);
        return caught + (ok.GetType() == typeof(object).GetType() ? 1 : 0);
    }
    public static int TypeInstMetadata(int x)
    {
        Type rt = typeof(int).GetType();
        int score = 0;
        if (rt.Name == "RuntimeType") score |= 1;
        if (rt.Namespace == "System") score |= 2;
        if (rt.FullName == "System.RuntimeType") score |= 4;
        if (rt.IsSealed && rt.IsClass && !rt.IsAbstract && !rt.IsPublic && rt.IsNotPublic && !rt.IsVisible) score |= 8;
        if (rt.BaseType == typeof(TypeInfo)) score |= 16;
        if (rt.BaseType.BaseType == typeof(Type)) score |= 32;
        if (rt.BaseType.BaseType.BaseType == typeof(MemberInfo)) score |= 64;
        if (rt.BaseType.BaseType.BaseType.BaseType == typeof(object)) score |= 128;
        if (rt.BaseType.BaseType.BaseType.BaseType.BaseType == null) score |= 256;
        if (Type.GetTypeCode(rt) == TypeCode.Object) score |= 512;
        return score;
    }
    public static int TypeInstRelations(int x)
    {
        Type rt = typeof(int).GetType();
        int score = 0;
        if (typeof(Type).IsAssignableFrom(rt)) score |= 1;
        if (typeof(TypeInfo).IsAssignableFrom(rt)) score |= 2;
        if (typeof(MemberInfo).IsAssignableFrom(rt)) score |= 4;
        if (typeof(object).IsAssignableFrom(rt)) score |= 8;
        if (rt.IsSubclassOf(typeof(Type))) score |= 16;
        if (rt.IsSubclassOf(typeof(object))) score |= 32;
        if (!typeof(Type).IsAssignableFrom(typeof(Child))) score |= 64;
        if (!typeof(Child).IsAssignableFrom(rt)) score |= 128;
        if (!rt.Equals(typeof(Type))) score |= 256;
        if (rt.Equals(typeof(string).GetType())) score |= 512;
        return score;
    }
    public static int TypeInstAndStaticCoexist(int x)
    {
        Type found = Type.GetType("Child");
        Type missing = Type.GetType("NoSuchTypeName", false);
        int score = 0;
        if (found == typeof(Child)) score |= 1;
        if (missing == null) score |= 2;
        if (found.GetType() == typeof(int).GetType()) score |= 4;
        if (Type.GetType("System.Int32") == typeof(int)) score |= 8;
        return score;
    }
    public static int TypeInstAcrossGC(int x)
    {
        Type a = typeof(int).GetType();
        GC.Collect();
        Type b = typeof(string).GetType();
        return a == b && a.FullName == "System.RuntimeType" ? 1 : 0;
    }

    // --- 2. Object.GetType() expanded receivers: Arrays ---
    public static int ArrAllPrimitives(int x)
    {
        int score = 0;
        if (new bool[1].GetType() == typeof(bool[])) score |= 1;
        if (new char[1].GetType() == typeof(char[])) score |= 2;
        if (new sbyte[1].GetType() == typeof(sbyte[])) score |= 4;
        if (new byte[1].GetType() == typeof(byte[])) score |= 8;
        if (new short[1].GetType() == typeof(short[])) score |= 16;
        if (new ushort[1].GetType() == typeof(ushort[])) score |= 32;
        if (new int[1].GetType() == typeof(int[])) score |= 64;
        if (new uint[1].GetType() == typeof(uint[])) score |= 128;
        if (new long[1].GetType() == typeof(long[])) score |= 256;
        if (new ulong[1].GetType() == typeof(ulong[])) score |= 512;
        if (new float[1].GetType() == typeof(float[])) score |= 1024;
        if (new double[1].GetType() == typeof(double[])) score |= 2048;
        if (new string[1].GetType() == typeof(string[])) score |= 4096;
        if (new object[1].GetType() == typeof(object[])) score |= 8192;
        return score;
    }
    public static int ArrDoubleDetails(int x)
    {
        double[] a = new double[(x & 3) + 1];
        Type t = a.GetType();
        int score = 0;
        if (t == typeof(double[])) score |= 1;
        if (t == new double[0].GetType()) score |= 2;
        if (t != typeof(float[])) score |= 4;
        if (t.GetElementType() == typeof(double)) score |= 8;
        if (t.FullName == "System.Double[]") score |= 16;
        if (t.IsSZArray && t.IsArray && t.GetArrayRank() == 1) score |= 32;
        if (t.BaseType == typeof(Array)) score |= 64;
        if (typeof(Array).IsAssignableFrom(t)) score |= 128;
        return score;
    }
    public static int ArrDoubleNull(int x)
    {
        double[] a = null;
        try { return a.GetType() == typeof(double[]) ? 1 : 0; }
        catch (NullReferenceException) { return -13; }
    }
    public static int ArrDecimalDetails(int x)
    {
        decimal[] a = new decimal[(x & 3) + 1];
        Type t = a.GetType();
        int score = 0;
        if (t == typeof(decimal[])) score |= 1;
        if (t == new decimal[0].GetType()) score |= 2;
        if (t != typeof(double[])) score |= 4;
        if (t.GetElementType() == typeof(decimal)) score |= 8;
        if (t.FullName == "System.Decimal[]") score |= 16;
        if (t.IsSZArray && t.IsArray && t.GetArrayRank() == 1) score |= 32;
        if (t.BaseType == typeof(Array)) score |= 64;
        if (typeof(Array).IsAssignableFrom(t)) score |= 128;
        if (typeof(decimal).MakeArrayType() == t) score |= 256;
        return score;
    }
    public static int ArrDecimalNull(int x)
    {
        decimal[] a = null;
        try { return a.GetType() == typeof(decimal[]) ? 1 : 0; }
        catch (NullReferenceException) { return -14; }
    }
    public static int ArrTimeSpanAndRange(int x)
    {
        int score = 0;
        if (new TimeSpan[1].GetType() == typeof(TimeSpan[])) score |= 1;
        if (new TimeSpan[1].GetType().GetElementType() == typeof(TimeSpan)) score |= 2;
        if (new Range[1].GetType() == typeof(Range[])) score |= 4;
        if (new Range[1].GetType().FullName == "System.Range[]") score |= 8;
        if (new TimeSpan[1].GetType().GetArrayRank() == 1) score |= 16;
        return score;
    }
    public static int ArrDerivedCovariant(int x)
    {
        Base[] arr = x < 0 ? new Child[1] : new Base[1];
        Type t = arr.GetType();
        return t == typeof(Child[]) ? 2 : t == typeof(Base[]) ? 1 : 0;
    }
    public static int ArrStructAndMatrix(int x)
    {
        int score = 0;
        if (new ValueExample[1].GetType() == typeof(ValueExample[])) score |= 1;
        if (new int[1, 2].GetType() == typeof(int[,])) score |= 2;
        Array erased = new byte[2];
        if (erased.GetType() == typeof(byte[])) score |= 4;
        object objArr = new int[2];
        if (objArr.GetType() == typeof(int[])) score |= 8;
        return score;
    }

    // --- 3. Object.GetType() expanded receivers: Lists & Builder & Streams ---
    public static int ListIntDetails(int x)
    {
        List<int> list = new List<int>();
        list.Add(x);
        Type t = list.GetType();
        int score = 0;
        if (t == new List<int>().GetType()) score |= 1;
        if (t == typeof(List<int>)) score |= 2;
        if (t != typeof(int[])) score |= 4;
        if (t.Name == "List`1") score |= 8;
        if (t.Namespace == "System.Collections.Generic") score |= 16;
        if (t.IsGenericType && t.IsConstructedGenericType && !t.IsGenericTypeDefinition) score |= 32;
        if (t.IsClass && !t.IsValueType && !t.IsSealed && t.IsPublic) score |= 64;
        if (t.BaseType == typeof(object)) score |= 128;
        return score;
    }
    public static int ListIntNull(int x)
    {
        List<int> list = null;
        try { return list.GetType() == typeof(List<int>) ? 1 : 0; }
        catch (NullReferenceException) { return -15; }
    }
    public static int BuilderDetails(int x)
    {
        StringBuilder sb = new StringBuilder();
        sb.Append('a');
        Type t = sb.GetType();
        int score = 0;
        if (t == new StringBuilder().GetType()) score |= 1;
        if (t == typeof(StringBuilder)) score |= 2;
        if (t.FullName == "System.Text.StringBuilder") score |= 4;
        if (t.IsSealed && t.IsClass && t.BaseType == typeof(object)) score |= 8;
        return score;
    }
    public static int BuilderNull(int x)
    {
        StringBuilder sb = null;
        try { return sb.GetType() == typeof(StringBuilder) ? 1 : 0; }
        catch (NullReferenceException) { return -16; }
    }
    public static int StreamDerived(int x)
    {
        Stream s = new MemoryStream();
        return s.GetType() == typeof(MemoryStream) && s.GetType() != typeof(Stream) ? 1 : 0;
    }

    // --- 4. Object.GetType() expanded receivers: Boxed primitives / values / nullable ---
    public static int BoxAllPrimitives(int x)
    {
        int score = 0;
        if (((object)(x != 0)).GetType() == typeof(bool)) score |= 1;
        if (((object)'Z').GetType() == typeof(char)) score |= 2;
        if (((object)(sbyte)x).GetType() == typeof(sbyte)) score |= 4;
        if (((object)(byte)x).GetType() == typeof(byte)) score |= 8;
        if (((object)(short)x).GetType() == typeof(short)) score |= 16;
        if (((object)(ushort)x).GetType() == typeof(ushort)) score |= 32;
        if (((object)x).GetType() == typeof(int)) score |= 64;
        if (((object)(uint)x).GetType() == typeof(uint)) score |= 128;
        if (((object)(long)x).GetType() == typeof(long)) score |= 256;
        if (((object)(ulong)(uint)x).GetType() == typeof(ulong)) score |= 512;
        if (((object)(float)x).GetType() == typeof(float)) score |= 1024;
        if (((object)(double)x).GetType() == typeof(double)) score |= 2048;
        return score;
    }
    public static int BoxDecimalAndDates(int x)
    {
        int score = 0;
        decimal d = new decimal(x);
        if (((object)d).GetType() == typeof(decimal)) score |= 1;
        if (((object)d).GetType().FullName == "System.Decimal") score |= 2;
        if (((object)DateTime.UnixEpoch).GetType() == typeof(DateTime)) score |= 4;
        if (((object)DateTimeOffset.UnixEpoch).GetType() == typeof(DateTimeOffset)) score |= 8;
        if (((object)TimeSpan.Zero).GetType() == typeof(TimeSpan)) score |= 16;
        if (((object)Guid.Empty).GetType() == typeof(Guid)) score |= 32;
        if (((object)new DateOnly(2026, 12, 28)).GetType() == typeof(DateOnly)) score |= 64;
        if (((object)new TimeOnly(10, 30)).GetType() == typeof(TimeOnly)) score |= 128;
        return score;
    }
    public static unsafe int BoxNativeIntsAndSizeof(int x)
    {
        int score = 0;
        if (((object)(nint)x).GetType() == typeof(nint)) score |= 1;
        if (((object)(nuint)(uint)x).GetType() == typeof(nuint)) score |= 2;
        if (typeof(nint).FullName == "System.IntPtr" && typeof(nint).IsPrimitive) score |= 4;
        if (typeof(nuint).FullName == "System.UIntPtr" && typeof(nuint).IsPrimitive) score |= 8;
        if (typeof(nint) != typeof(long) && typeof(nuint) != typeof(ulong)) score |= 16;
        if (sizeof(nint) == IntPtr.Size && sizeof(nuint) == UIntPtr.Size) score |= 32;
        return score;
    }
    public static int BoxNullableAndEnumStruct(int x)
    {
        int score = 0;
        int? present = x;
        if (((object)present).GetType() == typeof(int)) score |= 1;
        int? empty = null;
        try { _ = ((object)empty).GetType(); }
        catch (NullReferenceException) { score |= 2; }
        long? wide = x;
        if (((object)wide).GetType() == typeof(long)) score |= 4;
        if (((object)(Flag)(x & 1)).GetType() == typeof(Flag)) score |= 8;
        if (((object)new ValueExample { Value = x }).GetType() == typeof(ValueExample)) score |= 16;
        return score;
    }

    // --- 5. Strings / Derived / Interfaces / Exceptions / Hiding ---
    public static int StringsAndDerived(int x)
    {
        int score = 0;
        if ("hello".GetType() == typeof(string)) score |= 1;
        if (((object)"hello").GetType() == typeof(string)) score |= 2;
        string s = null;
        try { _ = s.GetType(); }
        catch (NullReferenceException) { score |= 4; }
        IMarker m = x < 0 ? (IMarker)new Child() : new Base();
        if (m.GetType() == (x < 0 ? typeof(Child) : typeof(Base))) score |= 8;
        if (((object)new Shadow()).GetType() == typeof(Shadow) &&
            new ShadowInt().GetType() == 77 && ((object)new ShadowInt()).GetType() == typeof(ShadowInt)) score |= 16;
        if (new Box<int>().GetType() == typeof(Box<int>) && ((object)new Box<string>()).GetType() == typeof(Box<string>)) score |= 32;
        return score;
    }
    public static int ExceptionsDerived(int x)
    {
        int score = 0;
        if (new ArgumentException().GetType() == typeof(ArgumentException)) score |= 1;
        if (((object)new ArgumentException()).GetType() == typeof(ArgumentException)) score |= 2;
        if (((Exception)new LocalEx()).GetType() == typeof(LocalEx)) score |= 4;
        if (((object)new LocalEx()).GetType() == typeof(LocalEx)) score |= 8;
        Exception e = null;
        try { _ = e.GetType(); }
        catch (NullReferenceException) { score |= 16; }
        return score;
    }

    public static void Main(string[] args)
    {
        var core = typeof(object).Module;
        var typeGet = typeof(Type).GetMethod("GetType", BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly, null, Type.EmptyTypes, null)!;
        var objGet = typeof(object).GetMethod("GetType", Type.EmptyTypes)!;
        var staticGet = typeof(Type).GetMethod("GetType", BindingFlags.Public | BindingFlags.Static, null, [typeof(string)], null)!;
        if (Environment.Version.ToString() != "10.0.14" ||
            (args.Length > 0 && !File.ReadAllBytes(core.FullyQualifiedName).SequenceEqual(File.ReadAllBytes(args[0]))) ||
            typeGet.MetadataToken != 0x06000A84 || typeGet.IsStatic || typeGet.IsVirtual || typeGet.ReturnType != typeof(Type) ||
            Convert.ToHexString(typeGet.GetMethodBody()!.GetILAsByteArray()!) != "0228EB0600062A" ||
            objGet.MetadataToken != 0x060006EB || staticGet.MetadataToken != 0x06000A7D || !staticGet.IsStatic)
            throw new InvalidDataException("CoreLib GetType contract mismatch");

        var methods = typeof(Entry).GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)
            .Where(m => m.Name != "Main")
            .OrderBy(m => m.MetadataToken)
            .ToArray();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var m in methods)
        {
            var il = m.GetMethodBody()!.GetILAsByteArray()!;
            for (int pc = 0; pc + 5 <= il.Length; pc++)
            {
                if (il[pc] != 0x28 && il[pc] != 0x6F) continue;
                int op = BitConverter.ToInt32(il, pc + 1);
                if ((op >> 24) != 0x0A) continue;
                MethodBase target;
                try { target = m.Module.ResolveMethod(op)!; } catch { continue; }
                if (target.Module == core && target.Name == "GetType" &&
                    (target.MetadataToken == 0x06000A84 || target.MetadataToken == 0x060006EB || target.MetadataToken == 0x06000A7D))
                {
                    Console.Error.WriteLine($"Entry::{m.Name}\tIL_{pc:X4}\t{il[pc]:X2}\t{op:X8}\t{target.MetadataToken:X8}\t{m.MetadataToken:X8}");
                }
            }
            var fn = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), m);
            Console.WriteLine("Entry\t" + m.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
        }
    }
}
