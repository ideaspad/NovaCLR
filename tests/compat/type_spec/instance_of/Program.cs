extern alias North;
extern alias South;

using System;
using System.Globalization;
using System.Reflection;
using First = North::Mirror.Entry;
using Second = South::Mirror.Entry;

namespace Mirror
{
    public struct Entry
    {
        public int Value;
    }
}

public struct Other
{
    public int Value;
}

public sealed class OneArgument<T>
{
}

public sealed class ThreeArguments<T, U, V>
{
}

public sealed class Marker
{
}

public sealed class Container<T>
{
    public sealed class Item<U>
    {
    }
}

public static class InstanceCases
{
    private static Type Grid<T>() => typeof(T[,]);

    public static int OpenNullable(int x)
    {
        Type open = typeof(Nullable<>);
        Type[] list = open.GetGenericArguments();
        if (list.Length != 1 || !list[0].IsGenericParameter || list[0].GenericParameterPosition != 0) return -1;
        if (list[0].DeclaringType != open || list[0].IsGenericType || list[0].IsGenericTypeDefinition) return -2;
        if (list[0].GetGenericArguments().Length != 0 || list[0].GenericTypeArguments.Length != 0) return -3;
        if (System.Nullable.GetUnderlyingType(list[0]) != null || open.GenericTypeArguments.Length != 0) return -4;
        return x ^ 199;
    }

    public static int OpenLocal(int x)
    {
        Type owner = typeof(ThreeArguments<,,>);
        Type[] args = owner.GetGenericArguments();
        if (args.Length != 3 || !owner.IsGenericType || !owner.IsGenericTypeDefinition) return -1;
        for (int i = 0; i < args.Length; ++i)
        {
            Type item = args[i];
            if (!item.IsGenericParameter || item.GenericParameterPosition != i || item.DeclaringType != owner)
                return -2;
        }
        if (args[0] == args[1] || args[1] == args[2] || args[0] == args[2]) return -3;
        return x ^ 211;
    }

    public static int OpenFramework(int x)
    {
        Type owner = typeof(Func<,,>);
        Type[] args = owner.GetGenericArguments();
        if (args.Length != 3 || owner.GenericTypeArguments.Length != 0) return -1;
        if (args[0].GenericParameterPosition != 0 || args[1].GenericParameterPosition != 1 ||
            args[2].GenericParameterPosition != 2) return -2;
        if (args[0].DeclaringType != owner || args[2].DeclaringType != owner) return -3;
        if (args[2] != typeof(Func<string, int, long>).GetGenericTypeDefinition().GetGenericArguments()[2]) return -4;
        return x ^ 223;
    }

    public static int ParameterIdentity(int x)
    {
        Type left = typeof(OneArgument<>).GetGenericArguments()[0];
        Type right = typeof(ThreeArguments<,,>).GetGenericArguments()[0];
        Type core = typeof(Nullable<>).GetGenericArguments()[0];
        if (left == right || left == core || right == core) return -1;
        if (left != typeof(OneArgument<int>).GetGenericTypeDefinition().GetGenericArguments()[0]) return -2;
        if (left.DeclaringType != typeof(OneArgument<>) || core.DeclaringType != typeof(Nullable<>)) return -3;
        if (core == typeof(Tuple<,>).GetGenericArguments()[0]) return -4;
        return x ^ 227;
    }

    public static int OpenCopies(int x)
    {
        Type owner = typeof(Tuple<,>);
        Type[] a = owner.GetGenericArguments();
        Type[] b = owner.GetGenericArguments();
        if (a == b || a[0] != b[0] || a[1] != b[1]) return -1;
        a[0] = typeof(int);
        b[1] = null;
        if (!b[0].IsGenericParameter || !a[1].IsGenericParameter) return -2;
        if (a[1] != owner.GetGenericArguments()[1] || b[0] != owner.GetGenericArguments()[0]) return -3;
        return x ^ 229;
    }

    public static int ParameterPositionError(int x)
    {
        try
        {
            Type value = x == 0 ? typeof(int) : typeof(ThreeArguments<int, string, long>);
            return value.GenericParameterPosition;
        }
        catch (InvalidOperationException)
        {
            return x ^ 233;
        }
    }

    public static int ParameterScope(int x)
    {
        Type a = typeof(ThreeArguments<First, Second, Mirror.Entry>).GetGenericTypeDefinition();
        Type b = typeof(ThreeArguments<Second, First, int>).GetGenericTypeDefinition();
        Type[] p = a.GetGenericArguments();
        Type[] q = b.GetGenericArguments();
        if (p.Length != 3 || q.Length != 3 || p[0] != q[0] || p[1] != q[1] || p[2] != q[2]) return -1;
        if (p[0].DeclaringType != typeof(ThreeArguments<,,>) || p[0] == typeof(First)) return -2;
        if (typeof(Tuple<First, Second>).GetGenericTypeDefinition().GetGenericArguments()[1] == q[1]) return -3;
        return x ^ 239;
    }

    public static int ParameterFlags(int x)
    {
        Type owner = typeof(ValueTuple<,>);
        Type variable = owner.GetGenericArguments()[1];
        if (!owner.ContainsGenericParameters || !variable.ContainsGenericParameters) return -1;
        if (owner.IsGenericParameter || typeof(int).IsGenericParameter || typeof(string).ContainsGenericParameters)
            return -2;
        if (typeof(OneArgument<int>).ContainsGenericParameters || typeof(int?).ContainsGenericParameters) return -3;
        if (!variable.IsGenericParameter || variable.DeclaringType != owner) return -4;
        return x ^ 241;
    }

    public static int ParameterEnclosing(int x)
    {
        Type outer = typeof(Container<>);
        Type nested = typeof(Container<>.Item<>);
        Type[] args = nested.GetGenericArguments();
        if (args.Length != 2 || args[0].GenericParameterPosition != 0 || args[1].GenericParameterPosition != 1)
            return -1;
        if (args[0].DeclaringType != nested || args[1].DeclaringType != nested || nested.DeclaringType != outer)
            return -2;
        if (outer.DeclaringType != null || args[0] == outer.GetGenericArguments()[0]) return -3;
        return x ^ 251;
    }

    public static int ParameterTokens(int x)
    {
        Type owner = typeof(ThreeArguments<,,>);
        Type[] parameters = owner.GetGenericArguments();
        int row = parameters[0].MetadataToken;
        if ((row >> 24) != 0x2a || row + 1 != parameters[1].MetadataToken ||
            row + 2 != parameters[2].MetadataToken) return -1;
        if (owner.MetadataToken != typeof(ThreeArguments<long, string, int>).MetadataToken ||
            row == typeof(OneArgument<>).GetGenericArguments()[0].MetadataToken) return -2;
        if (typeof(Nullable<>).MetadataToken != typeof(int?).MetadataToken ||
            (typeof(Nullable<>).GetGenericArguments()[0].MetadataToken >> 24) != 0x2a) return -3;
        Type f = typeof(Func<,,>);
        if (f.MetadataToken != typeof(Func<string, int, long>).MetadataToken) return -4;
        Type parameter = f.GetGenericArguments()[2];
        if ((parameter.MetadataToken >> 24) != 0x2a ||
            parameter.DeclaringType.MetadataToken != f.MetadataToken) return -5;
        return x ^ 257;
    }

    public static int CrossTokenOwners(int x)
    {
        Type owner = typeof(ThreeArguments<First, Second, Mirror.Entry>);
        Type[] args = owner.GetGenericArguments();
        if (args[0] == args[1] || args[0].MetadataToken != args[1].MetadataToken) return -1;
        Type variable = owner.GetGenericTypeDefinition().GetGenericArguments()[0];
        Type reverse = typeof(ThreeArguments<Second, First, int>);
        Type same = reverse.GetGenericTypeDefinition().GetGenericArguments()[0];
        if (variable != same || variable.MetadataToken != same.MetadataToken) return -2;
        if (owner.MetadataToken != reverse.MetadataToken ||
            variable.DeclaringType.MetadataToken != owner.MetadataToken) return -3;
        return x ^ 263;
    }

    public static int ParameterRepeat(int x)
    {
        Type first = typeof(ThreeArguments<,,>).GetGenericArguments()[2];
        Type second = typeof(Func<,,>).GetGenericArguments()[2];
        for (int i = 0; i < 5; ++i)
        {
            if (first == second || first.GenericParameterPosition != second.GenericParameterPosition) return -1;
            if (first.DeclaringType.GetGenericArguments()[2] != first) return -2;
            if (second.DeclaringType.GetGenericArguments()[2] != second) return -3;
            x = unchecked(x * 5 + 13);
        }
        return x;
    }

    public static int CrossArguments(int x)
    {
        Type[] args = typeof(ThreeArguments<First, Second, Mirror.Entry>).GetGenericArguments();
        if (args.Length != 3 || args[0] != typeof(First) || args[1] != typeof(Second) ||
            args[2] != typeof(Mirror.Entry)) return -1;
        if (args[0] == args[1] || args[1] == args[2] || args[0] == args[2]) return -2;
        Type[] reversed = typeof(ThreeArguments<Second, First, Second>).GenericTypeArguments;
        if (reversed[0] != args[1] || reversed[1] != args[0] || reversed[2] != args[1]) return -3;
        if (reversed[0].GetGenericArguments().Length != 0) return -4;
        return x ^ 173;
    }

    public static int CrossArgumentArrays(int x)
    {
        Type[] args = typeof(ThreeArguments<First[,], Second[,,], Mirror.Entry[,]>).GenericTypeArguments;
        if (args[0] != typeof(First[,]) || args[1] != typeof(Second[,,]) || args[2] != typeof(Mirror.Entry[,]))
            return -1;
        if (args[0] == args[2] || args[0].GetGenericArguments().Length != 0) return -2;
        if (args[0].GetElementType() != typeof(First) || args[1].GetElementType() != typeof(Second)) return -3;
        return x ^ 179;
    }

    public static int CrossArgumentCopies(int x)
    {
        Type t = typeof(ThreeArguments<First, Second, int>);
        Type[] a = t.GetGenericArguments();
        Type[] alias = a;
        Type[] b = t.GenericTypeArguments;
        a[0] = b[1];
        alias[1] = typeof(Mirror.Entry);
        if (a[0] != typeof(Second) || a[1] != typeof(Mirror.Entry) || b[0] != typeof(First)) return -1;
        if (t.GetGenericArguments()[1] != typeof(Second)) return -2;
        return x ^ 181;
    }

    public static int FrameworkArguments(int x)
    {
        Type first = typeof(Tuple<int, string>);
        Type second = typeof(ValueTuple<int, string>);
        if (!first.IsGenericType || first.IsGenericTypeDefinition || !second.IsGenericType) return -1;
        Type[] pair = first.GetGenericArguments();
        if (pair.Length != 2 || pair[0] != typeof(int) || pair[1] != typeof(string)) return -2;
        Type[] value = second.GenericTypeArguments;
        if (value[0] != pair[0] || value[1] != pair[1]) return -3;
        if (first.GetGenericTypeDefinition() == second.GetGenericTypeDefinition()) return -4;
        if (first.GetGenericTypeDefinition() != typeof(Tuple<,>)) return -5;
        if (first.GetGenericTypeDefinition().GenericTypeArguments.Length != 0) return -6;
        if (System.Nullable.GetUnderlyingType(second) != null) return -7;
        return x ^ 191;
    }

    public static int FrameworkOrder(int x)
    {
        Type[] args = typeof(Func<string, int, long>).GenericTypeArguments;
        if (args.Length != 3 || args[0] != typeof(string) || args[1] != typeof(int) || args[2] != typeof(long))
            return -1;
        Type[] reverse = typeof(Tuple<Second, First>).GetGenericArguments();
        if (reverse[0] != typeof(Second) || reverse[1] != typeof(First)) return -2;
        if (typeof(Tuple<First, Second>) == typeof(Tuple<Second, First>)) return -3;
        if (typeof(Tuple<First, Second>).GetGenericTypeDefinition() != typeof(Tuple<int, string>).GetGenericTypeDefinition())
            return -4;
        return x ^ 193;
    }

    public static int DirectArguments(int x)
    {
        Type[] args = typeof(long?).GetGenericArguments();
        if (args.Length != 1 || args[0] != typeof(long)) return -1;
        args = typeof(OneArgument<bool>).GenericTypeArguments;
        if (args.Length != 1 || args[0] != typeof(bool)) return -2;
        if (typeof(ulong?).GenericTypeArguments[0] != typeof(ulong)) return -3;
        return x ^ 101;
    }

    public static int OrderedArguments(int x)
    {
        Type target = typeof(ThreeArguments<string, int, long>);
        Type[] args = target.GetGenericArguments();
        if (args.Length != 3 || args[0] != typeof(string) || args[1] != typeof(int) || args[2] != typeof(long))
            return -1;
        if (!target.IsGenericType || target.IsGenericTypeDefinition) return -2;
        if (!target.GetGenericTypeDefinition().IsGenericTypeDefinition) return -3;
        if (System.Nullable.GetUnderlyingType(target) != null) return -4;
        args = typeof(ThreeArguments<int, string, int>).GenericTypeArguments;
        if (args.Length != 3 || args[0] != args[2] || args[1] == args[0]) return -5;
        return x ^ 103;
    }

    public static int NarrowArguments(int x)
    {
        Type[] a = typeof(ThreeArguments<byte, sbyte, char>).GenericTypeArguments;
        if (a[0] != typeof(byte) || a[1] != typeof(sbyte) || a[2] != typeof(char)) return -1;
        a = typeof(ThreeArguments<short, ushort, uint>).GetGenericArguments();
        if (a[0] != typeof(short) || a[1] != typeof(ushort) || a[2] != typeof(uint)) return -2;
        a = typeof(ThreeArguments<float, double, bool>).GenericTypeArguments;
        if (a[0] != typeof(float) || a[1] != typeof(double) || a[2] != typeof(bool)) return -3;
        return x ^ 107;
    }

    public static int LocalArguments(int x)
    {
        Type[] args = typeof(ThreeArguments<Other, Marker, Mirror.Entry>).GetGenericArguments();
        if (args[0] != typeof(Other) || args[1] != typeof(Marker) || args[2] != typeof(Mirror.Entry)) return -1;
        if (typeof(OneArgument<Marker>).GenericTypeArguments[0] != typeof(Marker)) return -2;
        return x ^ 109;
    }

    public static int VectorArguments(int x)
    {
        Type[] args = typeof(ThreeArguments<int[], string[], Other[]>).GenericTypeArguments;
        if (args[0] != typeof(int[]) || args[1] != typeof(string[]) || args[2] != typeof(Other[])) return -1;
        args = typeof(ThreeArguments<byte[], char[], short[]>).GetGenericArguments();
        if (args[0] != typeof(byte[]) || args[1] != typeof(char[]) || args[2] != typeof(short[])) return -2;
        args = typeof(ThreeArguments<long[,], int[,,], Other[,]>).GenericTypeArguments;
        if (args[0] != typeof(long[,]) || args[1] != typeof(int[,,]) || args[2] != typeof(Other[,])) return -3;
        return x ^ 113;
    }

    public static int NestedArguments(int x)
    {
        Type leaf = typeof(OneArgument<OneArgument<uint>>).GetGenericArguments()[0];
        if (leaf != typeof(OneArgument<uint>) || leaf.GenericTypeArguments[0] != typeof(uint)) return -1;
        Type[] a = typeof(ThreeArguments<OneArgument<string>, OneArgument<Marker>, OneArgument<int[]>>)
            .GenericTypeArguments;
        if (a[0].GetGenericArguments()[0] != typeof(string)) return -2;
        if (a[1].GetGenericArguments()[0] != typeof(Marker)) return -3;
        if (a[2].GetGenericArguments()[0] != typeof(int[])) return -4;
        return x ^ 127;
    }

    public static int EmptyArguments(int x)
    {
        Type[] empty = typeof(Nullable<>).GenericTypeArguments;
        if (empty.Length != 0 || empty != typeof(string).GenericTypeArguments) return -1;
        if (typeof(int).GetGenericArguments().Length != 0) return -2;
        if (typeof(Other).GetGenericArguments().Length != 0) return -3;
        if (typeof(ThreeArguments<int, char, uint>).GetGenericTypeDefinition().GenericTypeArguments.Length != 0)
            return -4;
        if (typeof(int[,]).GenericTypeArguments.Length != 0) return -5;
        return x ^ 131;
    }

    public static int ArrayArguments(int x)
    {
        if (typeof(int[,]).GetGenericArguments().Length != 0) return -1;
        if (typeof(Other[]).GetGenericArguments().Length != 0) return -2;
        Type array = typeof(OneArgument<long>[,]);
        if (array.GenericTypeArguments.Length != 0) return -3;
        Type[] a = array.GetGenericArguments();
        if (a.Length != 1 || a[0] != typeof(long)) return -4;
        if (array.GetGenericArguments()[0] != typeof(long)) return -5;
        return x ^ 137;
    }

    public static int CopyArguments(int x)
    {
        Type t = typeof(ThreeArguments<int, string, Other>);
        Type[] a = t.GetGenericArguments();
        Type[] alias = a;
        Type[] b = t.GenericTypeArguments;
        if (a == b) return -1;
        a[0] = typeof(bool);
        alias[1] = null;
        if (alias[0] != typeof(bool) || a[1] != null) return -2;
        if (b[0] != typeof(int) || b[1] != typeof(string)) return -3;
        if (t.GetGenericArguments()[0] != typeof(int)) return -4;
        return x ^ 139;
    }

    public static int ArgumentBounds(int x)
    {
        try
        {
            return typeof(OneArgument<byte>).GenericTypeArguments[1] == null ? -1 : -2;
        }
        catch (IndexOutOfRangeException)
        {
            return x ^ 149;
        }
    }

    public static int ArgumentNullReceiver(int x)
    {
        Type t = x == 0 ? typeof(int?) : null;
        try
        {
            return t.GetGenericArguments()[0] == typeof(int) ? 17 : -1;
        }
        catch (NullReferenceException)
        {
            return x ^ 151;
        }
    }

    private static int WithArgument<T>(int x)
    {
        Type[] args = typeof(ThreeArguments<T, long, T>).GenericTypeArguments;
        if (args.Length != 3 || args[0] != args[2] || args[1] != typeof(long)) return -1;
        if (args[0] == typeof(int)) return x ^ 157;
        if (args[0] == typeof(byte)) return x ^ 163;
        return -2;
    }

    public static int ScopedArguments(int x)
    {
        if (WithArgument<int>(x) != (x ^ 157)) return -1;
        if (WithArgument<byte>(x) != (x ^ 163)) return -2;
        return x ^ 167;
    }

    public static int Underlying(int x)
    {
        if (System.Nullable.GetUnderlyingType(typeof(long?)) != typeof(long)) return -1;
        if (System.Nullable.GetUnderlyingType(typeof(bool?)) != typeof(bool)) return -2;
        if (System.Nullable.GetUnderlyingType(typeof(ulong?)) != typeof(ulong)) return -3;
        if (System.Nullable.GetUnderlyingType(typeof(char?)) != typeof(char)) return -4;
        if (System.Nullable.GetUnderlyingType(typeof(int?)) != typeof(int)) return -5;
        return x ^ 67;
    }

    public static int UnderlyingNarrow(int x)
    {
        if (System.Nullable.GetUnderlyingType(typeof(byte?)) != typeof(byte)) return -1;
        if (System.Nullable.GetUnderlyingType(typeof(sbyte?)) != typeof(sbyte)) return -2;
        if (System.Nullable.GetUnderlyingType(typeof(short?)) != typeof(short)) return -3;
        if (System.Nullable.GetUnderlyingType(typeof(ushort?)) != typeof(ushort)) return -4;
        if (System.Nullable.GetUnderlyingType(typeof(uint?)) != typeof(uint)) return -5;
        if (System.Nullable.GetUnderlyingType(typeof(float?)) != typeof(float)) return -6;
        if (System.Nullable.GetUnderlyingType(typeof(double?)) != typeof(double)) return -7;
        return x ^ 71;
    }

    public static int UnderlyingOther(int x)
    {
        if (System.Nullable.GetUnderlyingType(typeof(int)) != null) return -1;
        if (System.Nullable.GetUnderlyingType(typeof(int[,])) != null) return -2;
        if (System.Nullable.GetUnderlyingType(typeof(string)) != null) return -3;
        if (System.Nullable.GetUnderlyingType(typeof(First[,])) != null) return -4;
        if (System.Nullable.GetUnderlyingType(typeof(OneArgument<int>)) != null) return -5;
        if (System.Nullable.GetUnderlyingType(typeof(Nullable<>)) != null) return -6;
        return x ^ 73;
    }

    public static int UnderlyingNull(int x)
    {
        try
        {
            return System.Nullable.GetUnderlyingType(null) == null ? -1 : -2;
        }
        catch (ArgumentNullException error)
        {
            if (error.ParamName != "nullableType") return -3;
            return x ^ 79;
        }
    }

    public static int QueryFlags(int x)
    {
        if (!typeof(long?).IsGenericType || typeof(long?).IsGenericTypeDefinition) return -1;
        if (!typeof(Nullable<>).IsGenericType || !typeof(Nullable<>).IsGenericTypeDefinition) return -2;
        if (typeof(int[,]).IsGenericType || typeof(int).IsGenericTypeDefinition) return -3;
        if (!typeof(OneArgument<long>).IsGenericType || typeof(OneArgument<long>).IsGenericTypeDefinition) return -4;
        return x ^ 83;
    }

    public static int Definition(int x)
    {
        Type definition = typeof(long?).GetGenericTypeDefinition();
        if (definition != typeof(Nullable<>) || !definition.IsGenericTypeDefinition) return -1;
        if (definition != typeof(int?).GetGenericTypeDefinition()) return -2;
        if (definition.GetGenericTypeDefinition() != definition) return -3;
        if (System.Nullable.GetUnderlyingType(definition) != null) return -4;
        return x ^ 89;
    }

    public static int InvalidDefinition(int x)
    {
        try
        {
            return typeof(int[,]).GetGenericTypeDefinition() == null ? -1 : -2;
        }
        catch (InvalidOperationException)
        {
            return x ^ 97;
        }
    }

    public static int RepeatedUnderlying(int x)
    {
        Type value = typeof(uint?);
        for (int i = 0; i < 6; ++i)
        {
            if (System.Nullable.GetUnderlyingType(value) != typeof(uint)) return -1;
            if (value.GetGenericTypeDefinition() != typeof(Nullable<>)) return -2;
            x = unchecked(3 * x + 7);
        }
        return x;
    }

    public static int Instance(int x)
    {
        int[,] a = new int[2, 3];
        Type t = typeof(int[,]);
        if (!t.IsInstanceOfType(a) || t.IsInstanceOfType(null) || t.IsInstanceOfType(new int[1, 1, 1])) return -1;
        if (!typeof(uint[,]).IsInstanceOfType(a) || typeof(double[,]).IsInstanceOfType(a)) return -2;
        return x ^ t.GetArrayRank();
    }

    public static int Shapes(int x)
    {
        long[,] a = new long[1, 2];
        long[,,] b = new long[1, 1, 2];
        if (!Grid<long>().IsInstanceOfType(a) || !Grid<ulong>().IsInstanceOfType(a)) return -1;
        if (Grid<long>().IsInstanceOfType(b) || Grid<long>().IsInstanceOfType(new long[2])) return -2;
        if (!typeof(ulong[,,]).IsInstanceOfType(b) || typeof(long[]).IsInstanceOfType(b)) return -3;
        if (!typeof(object).IsInstanceOfType(b) || !typeof(Array).IsInstanceOfType(a)) return -4;
        return x ^ 75;
    }

    public static int Local(int x)
    {
        Mirror.Entry[,] cells = new Mirror.Entry[1, 2];
        cells[0, 1].Value = x;
        if (!Grid<Mirror.Entry>().IsInstanceOfType(cells) || Grid<Other>().IsInstanceOfType(cells)) return -1;
        if (Grid<object>().IsInstanceOfType(cells) || !typeof(Array).IsInstanceOfType(cells)) return -2;
        return cells[0, 1].Value ^ 41;
    }

    public static int Cross(int x)
    {
        Mirror.Entry[,] cells = new Mirror.Entry[1, 1];
        Type a = typeof(First[,]);
        Type b = typeof(Second[,]);
        if (a == b || a.FullName != b.FullName || a.FullName != cells.GetType().FullName) return -1;
        if (a.IsInstanceOfType(cells) || b.IsInstanceOfType(cells)) return -2;
        if (a.IsInstanceOfType(null) || b.IsInstanceOfType(new int[1, 1])) return -3;
        if (!typeof(Mirror.Entry[,]).IsInstanceOfType(cells)) return -4;
        return x ^ 39;
    }

    public static int Boxes(int x)
    {
        object a = x;
        if (!typeof(int).IsInstanceOfType(a) || !typeof(object).IsInstanceOfType(a)) return -1;
        if (typeof(long).IsInstanceOfType(a) || typeof(uint).IsInstanceOfType(a)) return -2;
        if (typeof(int).IsInstanceOfType(null) || typeof(string).IsInstanceOfType(a)) return -3;
        return x ^ 17;
    }

    public static int Nullable(int x)
    {
        int? absent = null;
        int? present = x;
        Type t = typeof(int?);
        if (t.IsInstanceOfType(absent) || !t.IsInstanceOfType(present)) return -1;
        if (t.IsInstanceOfType((long)x) || !t.IsInstanceOfType(x)) return -2;
        if (typeof(int).IsInstanceOfType(absent) || !typeof(int).IsInstanceOfType(present)) return -3;
        return x ^ 19;
    }

    public static int NullableScalars(int x)
    {
        bool? b = x != 0;
        long? value = x;
        long? missing = null;
        if (!typeof(bool?).IsInstanceOfType(b) || typeof(bool?).IsInstanceOfType(x)) return -1;
        if (!typeof(long?).IsInstanceOfType(value) || typeof(long?).IsInstanceOfType(missing)) return -2;
        if (typeof(ulong?).IsInstanceOfType(value) || typeof(long?).IsInstanceOfType(x)) return -3;
        if (!typeof(ulong?).IsInstanceOfType(unchecked((ulong)x))) return -4;
        if (typeof(long?) == typeof(ulong?) || typeof(int?) == typeof(long?)) return -5;
        return x ^ 53;
    }

    public static int NullableNarrow(int x)
    {
        if (!typeof(char?).IsInstanceOfType(unchecked((char)x)) || typeof(short?).IsInstanceOfType(x)) return -1;
        if (!typeof(uint?).IsInstanceOfType(unchecked((uint)x)) || typeof(byte?).IsInstanceOfType(x)) return -2;
        if (!typeof(byte?).IsInstanceOfType(unchecked((byte)x)) || typeof(sbyte?).IsInstanceOfType((byte)0)) return -3;
        if (typeof(uint?).IsInstanceOfType(null) || typeof(char?).IsInstanceOfType(unchecked((ushort)x))) return -4;
        return x ^ 57;
    }

    public static int NullReceiver(int x)
    {
        Type t = null;
        try
        {
            return t.IsInstanceOfType(null) ? -1 : -2;
        }
        catch (NullReferenceException)
        {
            return x ^ 37;
        }
    }

    private static bool Matches<T>(Array value) => typeof(T[,]).IsInstanceOfType(value);

    public static int Generic(int x)
    {
        int[,] a = new int[1, 2];
        if (!Matches<int>(a) || !Matches<uint>(a) || Matches<ulong>(a)) return -1;
        if (Matches<int>(new int[2]) || Matches<int>(new int[1, 2, 1]) || Matches<int>(null)) return -2;
        return x ^ 61;
    }

    public static int Covariant(int x)
    {
        string[] names = new string[1];
        if (!typeof(object[]).IsInstanceOfType(names) || !typeof(string[]).IsInstanceOfType(names)) return -1;
        if (typeof(object[]).IsInstanceOfType(new int[1]) || typeof(string[]).IsInstanceOfType(new object[1])) return -2;
        if (!typeof(string).IsInstanceOfType("native") || typeof(int).IsInstanceOfType("native")) return -3;
        return x ^ 21;
    }

    public static int Repeated(int x)
    {
        int[,] a = new int[1, 1];
        int result = x;
        Type yes = typeof(uint[,]);
        Type no = typeof(long[,]);
        for (int i = 0; i < 10; i++)
        {
            if (yes.IsInstanceOfType(a)) result = unchecked(result * 3 + 1);
            if (no.IsInstanceOfType(a)) return -1;
            if (yes.IsInstanceOfType(null)) return -2;
        }
        return result;
    }
}

public static class UnderlyingCases
{
    public static int OpenArguments(int x) => typeof(Nullable<>).GetGenericArguments().Length + x;
    public static int Wide(int x) => Nullable.GetUnderlyingType(typeof(long?)) == typeof(long) ? x : -1;
    public static int Existing(int x) => Nullable.GetUnderlyingType(typeof(int?)) == typeof(int) ? x : -2;
}

internal static class Program
{
    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (Environment.Version.Major != 10) throw new InvalidOperationException("requires .NET 10");
        if (typeof(First).MetadataToken != typeof(Second).MetadataToken ||
            typeof(First).Module.ModuleVersionId == typeof(Second).Module.ModuleVersionId ||
            typeof(First).FullName != typeof(Second).FullName || typeof(First).FullName != typeof(Mirror.Entry).FullName)
            throw new InvalidOperationException("expected same-name structs in separate images");
        if (UnderlyingCases.Wide(37) != 37 || UnderlyingCases.Existing(37) != 37)
            throw new InvalidOperationException("unexpected Nullable.GetUnderlyingType reference");
        int[] inputs = [int.MinValue, -31, -1, 0, 1, 97, int.MaxValue];
        foreach (MethodInfo method in typeof(InstanceCases).GetMethods(BindingFlags.DeclaredOnly |
                                                                      BindingFlags.Public | BindingFlags.Static))
        {
            var target = method.CreateDelegate<Func<int, int>>();
            Console.Write(method.Name);
            foreach (int x in inputs) Console.Write($" {x} {target(x)}");
            Console.WriteLine();
        }
    }
}
