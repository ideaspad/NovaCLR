using System;

namespace NullableLocation;

public static class Cases
{
    private ref struct Number
    {
        internal ref int Value;
        internal Number(ref int value) { Value = ref value; }
    }

    private ref struct Item
    {
        internal ref object Value;
        internal Item(ref object value) { Value = ref value; }
    }

    private static int[] numbers;
    private static object[] objects;
    private static object original;
    private static object other;
    private static int order;
    private static int atFilter;
    private static int atFinally;
    private static NullReferenceException filtered;
    private static NullReferenceException caught;

    private static void Begin(int path)
    {
        numbers = new int[] { 17, 0 };
        objects = new object[1];
        original = new object();
        other = new object();
        if (path == 2)
            objects[0] = original;
        filtered = caught = null;
        atFilter = atFinally = 0;
        order = 1;
    }

    private static void Step(int value)
    {
        order = order * 10 + value;
    }

    private static void Enter()
    {
        Step(2);
        numbers[1] = 23;
    }

    private static int Rhs()
    {
        Step(3);
        numbers[1] = 31;
        return 71;
    }

    private static object NewItem()
    {
        Step(3);
        numbers[1] = 31;
        return other;
    }

    private static bool Observe(NullReferenceException error)
    {
        Step(4);
        filtered = error;
        atFilter = numbers[1];
        return true;
    }

    private static void Finish()
    {
        Step(5);
        atFinally = numbers[1];
    }

    private static int Capture(NullReferenceException error)
    {
        Step(6);
        caught = error;
        return caught == filtered ? -1 : -2;
    }

    private static int ReadNumber(ref int value)
    {
        try
        {
            Enter();
            return value;
        }
        finally
        {
            Finish();
        }
    }

    private static int StoreNumber(ref int value)
    {
        try
        {
            Enter();
            value = Rhs();
            return 71;
        }
        finally
        {
            Finish();
        }
    }

    private static int ReadItem(ref object value)
    {
        try
        {
            Enter();
            return value == null ? 41 : 43;
        }
        finally
        {
            Finish();
        }
    }

    private static int StoreItem(ref object value)
    {
        try
        {
            Enter();
            value = NewItem();
            return 73;
        }
        finally
        {
            Finish();
        }
    }

    public static int IntRead(int path)
    {
        Begin(path);
        Number slot = default;
        if (path != 0)
            slot = new Number(ref numbers[0]);
        try
        {
            return ReadNumber(ref slot.Value);
        }
        catch (NullReferenceException ex) when (Observe(ex))
        {
            return Capture(ex);
        }
        finally
        {
            Step(7);
        }
    }

    public static int IntWrite(int path)
    {
        Begin(path);
        Number slot = default;
        if (path != 0)
            slot = new Number(ref numbers[0]);
        try
        {
            return StoreNumber(ref slot.Value);
        }
        catch (NullReferenceException ex) when (Observe(ex))
        {
            return Capture(ex);
        }
        finally
        {
            Step(7);
        }
    }

    public static int ObjectRead(int path)
    {
        Begin(path);
        Item slot = default;
        if (path != 0)
            slot = new Item(ref objects[0]);
        try
        {
            return ReadItem(ref slot.Value);
        }
        catch (NullReferenceException ex) when (Observe(ex))
        {
            return Capture(ex);
        }
        finally
        {
            Step(7);
        }
    }

    public static int ObjectWrite(int path)
    {
        Begin(path);
        Item slot = default;
        if (path != 0)
            slot = new Item(ref objects[0]);
        try
        {
            return StoreItem(ref slot.Value);
        }
        catch (NullReferenceException ex) when (Observe(ex))
        {
            return Capture(ex);
        }
        finally
        {
            Step(7);
        }
    }

    public static int Escape(int path)
    {
        Begin(path);
        Number slot = default;
        if (path != 0)
            slot = new Number(ref numbers[0]);
        try
        {
            return StoreNumber(ref slot.Value);
        }
        finally
        {
            Step(7);
        }
    }

    public static int Order() => order;
    public static int Code() => caught == null ? 0 : caught.HResult;
    public static int Write() => numbers[1];
    public static int Filter() => atFilter;
    public static int Cleanup() => atFinally;
    public static int NumberValue() => numbers[0];
    public static int ObjectValue() =>
        objects[0] == null ? 0 : objects[0] == original ? 1 : objects[0] == other ? 2 : -1;
    public static int Identity() => filtered == null ? 0 : caught == filtered ? 1 : -1;
    public static int FollowUp(int value) => order + value;

    public static Exception Failure => caught;
}
