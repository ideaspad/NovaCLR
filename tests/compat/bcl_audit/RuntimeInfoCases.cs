#nullable disable
using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class Entry
{
    public static int PlatformsAndEquality(int x)
    {
        OSPlatform win = OSPlatform.Windows;
        OSPlatform lin = OSPlatform.Linux;
        OSPlatform osx = OSPlatform.OSX;
        OSPlatform bsd = OSPlatform.FreeBSD;
        OSPlatform none = default;

        if (win.ToString() != "WINDOWS") return -1;
        if (lin.ToString() != "LINUX") return -2;
        if (osx.ToString() != "OSX") return -3;
        if (bsd.ToString() != "FREEBSD") return -4;
        if (none.ToString() != "" || !object.ReferenceEquals(none.ToString(), string.Empty)) return -5;

        OSPlatform winMixed = OSPlatform.Create("wiNDows");
        OSPlatform linMixed = OSPlatform.Create("Linux");
        OSPlatform osxMixed = OSPlatform.Create("osx");
        OSPlatform bsdMixed = OSPlatform.Create("FreeBSD");
        OSPlatform customA = OSPlatform.Create("MyCustomOS");
        OSPlatform customB = OSPlatform.Create("mycustomos");
        OSPlatform oneA = OSPlatform.Create("a");
        OSPlatform oneB = OSPlatform.Create("A");
        OSPlatform twoA = OSPlatform.Create("ab");
        OSPlatform twoB = OSPlatform.Create("AB");
        OSPlatform threeA = OSPlatform.Create("abc");
        OSPlatform threeB = OSPlatform.Create("ABC");
        OSPlatform fourA = OSPlatform.Create("abcd");
        OSPlatform fourB = OSPlatform.Create("ABCD");
        OSPlatform fiveA = OSPlatform.Create("abcde");
        OSPlatform fiveB = OSPlatform.Create("ABCDE");
        OSPlatform eightA = OSPlatform.Create("abcdefgh");
        OSPlatform eightB = OSPlatform.Create("ABCDEFGH");
        OSPlatform uniA = OSPlatform.Create("caf\u00e9");
        OSPlatform uniB = OSPlatform.Create("CAF\u00C9");

        if (!win.Equals(winMixed) || !(win == winMixed) || (win != winMixed)) return -10;
        if (!lin.Equals(linMixed) || !(lin == linMixed) || (lin != linMixed)) return -11;
        if (!osx.Equals(osxMixed) || !(osx == osxMixed) || (osx != osxMixed)) return -12;
        if (!bsd.Equals(bsdMixed) || !(bsd == bsdMixed) || (bsd != bsdMixed)) return -13;
        if (!customA.Equals(customB) || !(customA == customB) || (customA != customB)) return -14;
        if (!oneA.Equals(oneB) || !twoA.Equals(twoB) || !threeA.Equals(threeB)) return -15;
        if (!fourA.Equals(fourB) || !fiveA.Equals(fiveB) || !eightA.Equals(eightB)) return -16;
        if (!uniA.Equals(uniB) || uniA.Equals(customA)) return -17;

        if (win.Equals(lin) || (win == lin) || !(win != lin)) return -18;
        if (win.Equals(none) || none.Equals(win) || (win == none) || !(win != none)) return -19;
        if (!none.Equals(default(OSPlatform)) || !(none == default(OSPlatform)) || (none != default(OSPlatform))) return -20;

        // Object.Equals (boxed & non-OSPlatform)
        if (!win.Equals((object)winMixed)) return -21;
        if (win.Equals((object)lin)) return -22;
        if (win.Equals((object)"WINDOWS")) return -23;
        if (win.Equals((object)42)) return -24;
        if (win.Equals((object)null)) return -25;
        if (none.Equals((object)null)) return -26;
        if (!none.Equals((object)default(OSPlatform))) return -27;
        if (none.Equals((object)win)) return -28;

        // Deterministic Marvin hash invariants
        if (none.GetHashCode() != 0) return -30;
        if (win.GetHashCode() != winMixed.GetHashCode()) return -31;
        if (lin.GetHashCode() != linMixed.GetHashCode()) return -32;
        if (osx.GetHashCode() != osxMixed.GetHashCode()) return -33;
        if (bsd.GetHashCode() != bsdMixed.GetHashCode()) return -34;
        if (customA.GetHashCode() != customB.GetHashCode()) return -35;
        if (oneA.GetHashCode() != oneB.GetHashCode()) return -36;
        if (twoA.GetHashCode() != twoB.GetHashCode()) return -37;
        if (threeA.GetHashCode() != threeB.GetHashCode()) return -38;
        if (fourA.GetHashCode() != fourB.GetHashCode()) return -39;
        if (fiveA.GetHashCode() != fiveB.GetHashCode()) return -40;
        if (eightA.GetHashCode() != eightB.GetHashCode()) return -41;
        if (uniA.GetHashCode() != uniB.GetHashCode()) return -42;
        if (win.GetHashCode() == lin.GetHashCode()) return -43;

        return x ^ 0x1357;
    }

    public static int ConstrainedVirtuals(int x)
    {
        OSPlatform p = OSPlatform.Create("WinDowS");
        OSPlatform q = OSPlatform.Windows;
        OSPlatform none = default;

        // Roslyn emits constrained. OSPlatform callvirt Object::{ToString, GetHashCode, Equals}
        string s1 = p.ToString();
        string s2 = none.ToString();
        int h1 = p.GetHashCode();
        int h2 = q.GetHashCode();
        int h0 = none.GetHashCode();
        bool eq1 = p.Equals((object)q);
        bool eq2 = p.Equals((object)"WinDowS");
        bool eq3 = none.Equals((object)default(OSPlatform));
        bool eq4 = none.Equals((object)null);

        if (s1 != "WinDowS" || s2 != "") return -1;
        if (h1 != h2 || h0 != 0) return -2;
        if (!eq1 || eq2 || !eq3 || eq4) return -3;
        return x ^ 0x2468;
    }

    public static int RuntimeQueries(int x)
    {
        if (RuntimeInformation.ProcessArchitecture != Architecture.X64) return -1;
        Architecture osArch1 = RuntimeInformation.OSArchitecture;
        Architecture osArch2 = RuntimeInformation.OSArchitecture;
        if (osArch1 != Architecture.X64 || osArch2 != Architecture.X64) return -2;

        if (!RuntimeInformation.IsOSPlatform(OSPlatform.Windows)) return -3;
        if (!RuntimeInformation.IsOSPlatform(OSPlatform.Create("wiNDows"))) return -4;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Linux)) return -5;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.OSX)) return -6;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.FreeBSD)) return -7;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Create("Plan9"))) return -8;

        string fw = RuntimeInformation.FrameworkDescription;
        if (fw != ".NET 10.0.14") return -9;

        string d1 = RuntimeInformation.OSDescription;
        string d2 = RuntimeInformation.OSDescription;
        if (!object.ReferenceEquals(d1, d2)) return -10;
        var os = Environment.OSVersion;
        string expected = string.IsNullOrEmpty(os.ServicePack)
            ? "Microsoft Windows " + os.Version.ToString(3)
            : "Microsoft Windows " + os.Version.ToString(3) + " " + os.ServicePack;
        if (d1 != expected) return -11;

        return x ^ 0x369C;
    }

    public static int ExceptionContracts(int x)
    {
        int mask = 0;

        try
        {
            _ = OSPlatform.Create(null);
            return -1;
        }
        catch (ArgumentNullException e)
        {
            if (e.ParamName == "osPlatform" &&
                e.HResult == unchecked((int)0x80004003) &&
                e.Message == "Value cannot be null. (Parameter 'osPlatform')")
            {
                mask |= 1;
            }
            else return -2;
        }

        try
        {
            _ = OSPlatform.Create("");
            return -3;
        }
        catch (ArgumentNullException)
        {
            return -4;
        }
        catch (ArgumentException e)
        {
            if (e.ParamName == "osPlatform" &&
                e.HResult == unchecked((int)0x80070057) &&
                e.Message == "The value cannot be an empty string. (Parameter 'osPlatform')")
            {
                mask |= 2;
            }
            else return -5;
        }

        try
        {
            _ = RuntimeInformation.IsOSPlatform(default(OSPlatform));
            return -6;
        }
        catch (ArgumentNullException e)
        {
            if (e.ParamName == "platform" &&
                e.HResult == unchecked((int)0x80004003) &&
                e.Message == "Value cannot be null. (Parameter 'platform')")
            {
                mask |= 4;
            }
            else return -7;
        }

        return mask == 7 ? (x ^ 0x48AC) : -8;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference CreateAndVerifyRooted(int x, out int checkMask)
    {
        char[] chars = new char[] { 'D', 'y', 'n', 'O', 'S', '_', (char)('0' + (x & 7)) };
        string dyn = new string(chars);
        WeakReference wr = new WeakReference(dyn);
        OSPlatform p = OSPlatform.Create(dyn);
        dyn = null;
        GC.Collect();
        int mask = 0;
        if (wr.IsAlive && p.ToString().Length == 7) mask |= 1;
        OSPlatform q = p;
        p = default;
        GC.Collect();
        if (wr.IsAlive && q.Equals((object)q)) mask |= 2;
        q = default;
        checkMask = mask;
        return wr;
    }

    public static int GcRootingAndCache(int x)
    {
        // 1. OSPlatform local must root its dynamic backing string across GC.Collect(),
        //    and release it once its owning frame exits.
        int mask;
        WeakReference wr = CreateAndVerifyRooted(x, out mask);
        if (mask != 3) return -1;
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        if (wr.IsAlive) return -3;

        // 2. RuntimeInformation.OSDescription static cache must stay rooted across GC.Collect()
        //    and preserve object.ReferenceEquals.
        string d = RuntimeInformation.OSDescription;
        WeakReference wrDesc = new WeakReference(d);
        d = null;
        GC.Collect();
        if (!wrDesc.IsAlive) return -4;
        if (!object.ReferenceEquals(wrDesc.Target, RuntimeInformation.OSDescription)) return -5;

        // 3. OSPlatform.Windows static backing field must stay rooted across GC.Collect().
        string w = OSPlatform.Windows.ToString();
        WeakReference wrWin = new WeakReference(w);
        w = null;
        GC.Collect();
        if (!wrWin.IsAlive) return -6;
        if (!object.ReferenceEquals(wrWin.Target, OSPlatform.Windows.ToString())) return -7;

        return x ^ 0x5ACE;
    }
}

public static class FaultEntry
{
    public static int WindowsHash(int x)
    {
        return OSPlatform.Windows.GetHashCode() ^ (x & 0);
    }

    public static int UncaughtCreate(int x)
    {
        if (x == 1) _ = OSPlatform.Create(null);
        if (x == 2) _ = OSPlatform.Create("");
        return 1;
    }
}
