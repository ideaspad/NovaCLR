using System;

namespace Foreign;

public sealed class Cell<T>
{
    private int stage;
    public int Stage() => stage;

    public int Replace(int value)
    {
        if (value == 0) return stage;
        stage = 1;
        try
        {
            try { throw null!; }
            finally
            {
                stage = 2;
                stage = checked(int.MaxValue + value);
            }
        }
        finally { stage += 10; }
    }

    public int Leave(int value)
    {
        if (value == 0) return stage;
        stage = 9;
        try { throw null!; }
        finally { stage += 10; }
    }

    public int Keep(int value)
    {
        if (value == 0) return stage;
        stage = 3;
        try
        {
            try { throw null!; }
            finally
            {
                try { stage = checked(int.MaxValue + value); }
                catch (OverflowException) { stage = 4; }
            }
        }
        finally { stage += 10; }
    }

    public int Guard(int value)
    {
        stage = 5;
        try
        {
            try { throw null!; }
            finally { stage = 6; }
        }
        catch (NullReferenceException) when (stage == 5)
        {
            return unchecked(stage + value);
        }
        finally { stage += 10; }
    }

    public int Probe(int value)
    {
        stage = 7;
        try { throw null!; }
        catch (NullReferenceException) when (checked(int.MaxValue + value) == 0)
        {
            return -1;
        }
        catch (NullReferenceException)
        {
            stage = 8;
            throw;
        }
        finally { stage += 10; }
    }
}

public sealed class Ordinary
{
    private int stage;

    public int Run(int value)
    {
        if (value == 0) return stage;
        stage = 1;
        try
        {
            try { throw null!; }
            finally { stage += 2; }
        }
        catch (NullReferenceException) when (stage == 1)
        {
            return stage + value;
        }
        finally { stage += 10; }
    }

    public int Swap(int input)
    {
        if (input == 0) return stage;
        stage = 1;
        try
        {
            try { throw new InvalidOperationException(); }
            finally
            {
                stage = 2;
                throw new ArgumentException();
            }
        }
        catch (ArgumentException) when (stage == 2)
        {
            stage = 3;
            throw;
        }
        finally { stage += 10; }
    }
}
