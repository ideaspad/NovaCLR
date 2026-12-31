using System;

namespace Faults;

public static class Cases
{
    private sealed class Item { }
    private sealed class Other { }
    private sealed class Notice : Exception
    {
        private readonly string text;

        internal Notice(string value) : base(value)
        {
            text = value;
        }

        public override string Message => text;
    }

    private static object[] source;
    private static Item[] destination;
    private static object[] originals;
    private static int[] slots;
    private static int order;
    private static Exception filtered;
    private static Exception caught;
#if CUSTOM
    private static Notice notice;
#endif
    private static string parameter;
    private static string message;
#if SNAPSHOT
    private static char[] parameterUnits;
    private static char[] messageUnits;
#endif

    // Every input object is distinct and immutable. Zero and -1 are never valid inputs.
    private static int Label(object value)
    {
        if (value == null)
            return 0;
        for (int i = 0; i != originals.Length; ++i)
        {
            if (originals[i] == value)
                return i + 1;
        }
        return -1;
    }

    private static void Record(int stage)
    {
        order = unchecked(order * 10 + stage);
        int p = (stage - 1) * 5;
        slots[p] = Label(source[0]);
        slots[p + 1] = Label(source[1]);
        slots[p + 2] = Label(destination[0]);
        slots[p + 3] = Label(destination[1]);
        slots[p + 4] = Label(destination[2]);
    }

    private static bool Reject(Exception error)
    {
        filtered = error;
        Record(2);
        return false;
    }

    private static bool Accept(Exception error)
    {
        Record(3);
        return filtered == error;
    }

    private static void Apply(int input, object[] source, Item[] destination)
    {
#if CUSTOM || CUSTOM_CAST
        destination[0] = (Item)source[0];
        throw new Notice("X\0\u4E2D\uD800!\uDC00");
#elif START
        Array.Fill(destination, new Item(), input, 0);
#elif COUNT
        Array.Fill(destination, new Item(), 1, input);
#elif COVARIANT
        Array.Fill<object>(destination, source[1], 1, 2);
#elif PARTIAL
        Array.Copy(source, destination, 2);
#elif RELIABLE
        Array.ConstrainedCopy(source, 0, destination, 0, 2);
#elif MISMATCH
        Array.Copy(source, destination, 0);
#elif COPY_START
        Array.Copy(source, input, destination, 0, 1);
#elif COPY_DESTINATION
        Array.Copy(source, 0, destination, input, 1);
#elif COPY_LENGTH
        Array.Copy(source, 0, destination, 0, input);
#else
#error Select one operation.
#endif
    }

    public static int Execute(int input)
    {
        order = 0;
        caught = null;
#if CUSTOM
        notice = null;
#endif
        filtered = null;
#if SNAPSHOT
        parameterUnits = null;
        messageUnits = null;
#endif
        parameter = null;
        message = null;
#if MISMATCH
        var origin = new Other[] { new Other(), new Other() };
#else
        var origin = new object[] { new Item(), new Other() };
#endif
        var target = new Item[] { new Item(), new Item(), new Item() };
        source = origin;
        destination = target;
        originals = new object[] { source[0], source[1], destination[0], destination[1], destination[2] };
        slots = new int[35];
        Record(1);
        try
        {
            try
            {
                Apply(input, origin, target);
            }
            finally
            {
                Record(4);
            }
        }
        catch (Exception failure) when (Reject(failure))
        {
            return -2;
        }
        catch (Exception failure) when (Accept(failure))
        {
            caught = failure;
#if CUSTOM
            notice = (Notice)failure;
#endif
            Record(5);
        }
        finally
        {
            Record(6);
        }
        GC.Collect();
        Record(7);
        return caught == null || caught != filtered ? -3 : order;
    }

    // The .NET process also inspects this object independently of the scalar readers.
    public static Exception Failure => caught;

    public static int Snapshot(int index) => slots[index];

    public static int Status() => caught.HResult;

    public static int TypeCode()
    {
#if CUSTOM || CUSTOM_CAST
        // Notice is sealed, so this test uniquely identifies its runtime type.
        return caught is Notice ? 1 : 0;
#else
        Type actual = caught.GetType();
        if (actual == typeof(ArgumentOutOfRangeException))
            return 2;
        if (actual == typeof(ArrayTypeMismatchException))
            return 3;
        if (actual == typeof(InvalidCastException))
            return 4;
        if (actual == typeof(ArgumentException))
            return 5;
        return 0;
#endif
    }

    public static int HasArgument() => caught is ArgumentException ? 1 : 0;

    public static int ParameterLength()
    {
        parameter = caught is ArgumentException error ? error.ParamName : null;
#if SNAPSHOT
        parameterUnits = parameter == null ? null : parameter.AsSpan().ToArray();
#endif
        return parameter == null ? -1 : parameter.Length;
    }

    public static int ParameterUnit(int index)
    {
#if SNAPSHOT
        return parameterUnits[index];
#else
        return parameter[index];
#endif
    }

    public static int MessageLength()
    {
#if CUSTOM
        message = notice.Message;
#elif CUSTOM_CAST
        message = ((Notice)caught).Message;
#else
        message = caught.Message;
#endif
#if SNAPSHOT
        messageUnits = message == null ? null : message.AsSpan().ToArray();
#endif
        return message == null ? -1 : message.Length;
    }

    public static int MessageUnit(int index)
    {
#if SNAPSHOT
        return messageUnits[index];
#else
        string text = message;
        if ((uint)index >= (uint)text.Length)
            return -1;
        return text[index];
#endif
    }

    public static int FollowUp(int input) => unchecked(input + order);
}
