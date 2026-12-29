#nullable disable

using System;

public static class ThrowHelperCases
{
    // Against the five ABI inputs this gives equality, less, greater, and
    // opposite signs across both overflow boundaries.
    private static int Limit(int value) => value > 1 ? -1 : 1;

    public static int Negative(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfNegative(value);
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int NegativeOrZero(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfNegativeOrZero(value, null);
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int Zero(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfZero(value);
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int Equal(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfEqual(value, Limit(value), null);
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int NotEqual(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfNotEqual(value, Limit(value));
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int GreaterThan(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfGreaterThan(value, Limit(value), null);
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int GreaterThanOrEqual(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfGreaterThanOrEqual(value, Limit(value));
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int LessThan(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfLessThan(value, Limit(value), null);
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int LessThanOrEqual(int value)
    {
        try
        {
            ArgumentOutOfRangeException.ThrowIfLessThanOrEqual(value, Limit(value));
            return 1;
        }
        catch (ArgumentOutOfRangeException) { return -1; }
    }

    public static int NullObject(int value)
    {
        object argument = value < 0 ? null : new object();
        try
        {
            ArgumentNullException.ThrowIfNull(argument);
            return 1;
        }
        catch (ArgumentNullException) { return -1; }
    }

    private static string Text(int value) => value == 0 ? null : value == 1 ? "" :
        value < 0 ? "\u00a0\u2003\t" : "\u200b";

    public static int NullOrEmpty(int value)
    {
        try
        {
            ArgumentException.ThrowIfNullOrEmpty(Text(value));
            return 1;
        }
        catch (ArgumentNullException) { return -1; }
        catch (ArgumentException) { return -2; }
    }

    public static int NullOrWhiteSpace(int value)
    {
        try
        {
            ArgumentException.ThrowIfNullOrWhiteSpace(Text(value));
            return 1;
        }
        catch (ArgumentNullException) { return -1; }
        catch (ArgumentException) { return -2; }
    }
}
