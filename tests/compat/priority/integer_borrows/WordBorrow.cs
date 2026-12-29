using System;
using System.Runtime.InteropServices;
using Word = System.Int16;

// verify.py compiles this class with each requested primitive alias.
public static class WordBorrow
{
    private delegate int Edit(scoped ref Word value, in Word delta, out Word old, ref readonly Word bias);

    extension(ref Word value)
    {
        public void Offset(in Word delta, out Word prior)
        {
            prior = value;
            value = unchecked((Word)(value + delta));
        }
    }

    public static int Extension(int x)
    {
        Word n = unchecked((Word)(x ^ 0x7fff)), step = (Word)17;
        n.Offset(in step, out var old);
        return unchecked((int)n + (int)old * 3);
    }

    public static int Lambda(int x)
    {
        Edit edit = (scoped ref value, in delta, out old, ref readonly bias) =>
        {
            old = value;
            value = unchecked((Word)(value + delta));
            return unchecked((int)(value + bias));
        };
        Word n = unchecked((Word)(x - 1)), step = (Word)2, add = (Word)17;
        int result = edit(ref n, in step, out var before, in add);
        return unchecked(result + 7 * (int)n + 31 * (int)before);
    }

    private static int Add(scoped ref Word value, in Word delta, out Word old, ref readonly Word bias)
    {
        old = value;
        value = unchecked((Word)(value + delta));
        return unchecked((int)(old - bias));
    }

    public static int Alias(int x)
    {
        Edit edit = Add;
        Word n = unchecked((Word)(x + 1)), step = (Word)3;
        // The last argument sees the first argument's write before subtraction.
        int result = edit(ref n, in step, out var before, in n);
        return unchecked(result + 3 * (int)n + 71 * (int)before);
    }

    private sealed class Counter
    {
        public int Count;

        public int Step(scoped ref Word value, in Word delta, out Word old, ref readonly Word bias)
        {
            ++Count;
            old = value;
            value = unchecked((Word)(value - delta));
            return unchecked((int)(value + bias) + Count);
        }
    }

    public static int Multicast(int x)
    {
        var owner = new Counter();
        Edit edit = Add;
        edit += owner.Step;
        Word n = unchecked((Word)(x + 127)), step = (Word)5, add = (Word)11;
        int result = edit(ref n, in step, out var before, in add);
        return unchecked(result + 5 * (int)n + 13 * (int)before + 41 * owner.Count);
    }

    private static int Forward(Edit edit, scoped ref Word value, scoped in Word delta,
                               out Word old, ref readonly Word bias)
    {
        return edit(ref value, in delta, out old, in bias);
    }

    public static int Captured(int x)
    {
        int stamp = x ^ 12345;
        Edit edit = (scoped ref value, in delta, out old, ref readonly bias) =>
        {
            old = value;
            value = unchecked((Word)(delta - bias));
            return unchecked(++stamp + (int)old);
        };
        Word n = unchecked((Word)(x - 32768)), step = (Word)3, add = (Word)9;
        int result = Forward(edit, ref n, in step, out var before, in add);
        return unchecked(stamp + result + 3 * (int)n + 13 * (int)before);
    }

    public static int StopAndRecover(int x)
    {
        var owner = new Counter();
        Edit edit = (scoped ref value, in delta, out old, ref readonly bias) =>
        {
            old = value;
            value = unchecked((Word)(value + delta));
            throw new InvalidOperationException();
        };
        edit += owner.Step;
        Word n = unchecked((Word)x), step = (Word)5, add = (Word)11;
        try
        {
            return edit(ref n, in step, out _, in add);
        }
        catch (InvalidOperationException)
        {
            int changed = unchecked((int)n);
            edit = owner.Step;
            int result = edit(ref n, in step, out var before, in add);
            return unchecked(result + 7 * changed + 13 * (int)before + 53 * owner.Count);
        }
    }

    // Interop [In] on a writable ref does not provide C#'s IsReadOnly marker.
    private static void InOnly([In] ref Word value)
    {
        value = (Word)9;
    }

    public static int DirectionControl(int x)
    {
        Word n = unchecked((Word)x);
        InOnly(ref n);
        return unchecked((int)n);
    }
}
