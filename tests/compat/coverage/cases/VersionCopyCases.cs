using System;

public static class VersionCopyCases
{
    public static int Copy(int x)
    {
        Version original = new Version(x & 0xff, (x >> 8) & 0xff);
        Version copy = (Version)original.Clone();
        return copy.Major + 31 * copy.Minor;
    }
}
