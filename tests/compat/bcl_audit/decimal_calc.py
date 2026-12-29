"""TASK-034/054 System.Decimal arithmetic & rounding via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/decimal_calc.py --hosts HOSTS --runtime FX --out NEW [--baseline PREV]
Verifies all 27 public System.Decimal / System.Math arithmetic and rounding declarations
against SDK 10.0.403 / .NET 10.0.14 on both priority_plain and bcl_audit_host, including
dual load orders, refusal/tampering matrix, bare-load standalone control, and recovery.
"""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO = Path(__file__).resolve().parents[3]
for candidate in (HERE, REPO / "tests/compat/bcl_audit", REPO / "tools/compat/bcl_audit"):
    if candidate.is_dir() and str(candidate) not in sys.path:
        sys.path.insert(0, str(candidate))

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from linked_events import LinkedFrame, parse_events
from migration import require
from scalar_cases import args

LEGACY_OPS = {
    "00000014", "0000001C", "0000001D", "0000001E", "0000001F", "00000020",
    "00000021", "00000022", "00000023", "00000024", "00000025", "00000026", "00000027",
}

EXPECTED_ROOTS_MAIN = {
    "0600039B": "System.Decimal::Add",
    "060003EA": "System.Decimal::op_Addition",
    "060003C3": "System.Decimal::Subtract",
    "060003EB": "System.Decimal::op_Subtraction",
    "060003E8": "System.Decimal::op_Increment",
    "060003E9": "System.Decimal::op_Decrement",
    "060003BC": "System.Decimal::Multiply",
    "060003EC": "System.Decimal::op_Multiply",
    "060003A0": "System.Decimal::Divide",
    "060003ED": "System.Decimal::op_Division",
    "060003BB": "System.Decimal::Remainder",
    "060003EE": "System.Decimal::op_Modulus",
    "060003CE": "System.Decimal::Truncate",
    "06000691": "System.Math::Truncate",
    "060003A5": "System.Decimal::Floor",
    "0600065F": "System.Math::Floor",
    "0600039C": "System.Decimal::Ceiling",
    "06000651": "System.Math::Ceiling",
    "060003BE": "System.Decimal::Round",
    "060003BF": "System.Decimal::Round",
    "060003C0": "System.Decimal::Round",
    "060003C1": "System.Decimal::Round",
    "06000681": "System.Math::Round",
    "06000682": "System.Math::Round",
    "06000683": "System.Math::Round",
    "06000684": "System.Math::Round",
}

REQUIRED_INTERNAL_IL = {
    "06000451": "System.Decimal::.cctor",
    "06000480": "System.Decimal+DecCalc::.cctor",
    "06000481": "System.Decimal+DecCalc+PowerOvfl::.ctor",
    "06000388": "System.Decimal::.ctor",
    "06000395": "System.Decimal::.ctor",
    "06000CB5": "System.ArgumentOutOfRangeException::ThrowIfGreaterThan",
    "0600165A": "System.Int32::CompareTo",
    "06000471": "System.Decimal+DecCalc::DecAddSub",
    "0600046C": "System.Decimal+DecCalc::ScaleResult",
    "0600046D": "System.Decimal+DecCalc::DivByConst",
    "06000475": "System.Decimal+DecCalc::VarDecMul",
    "0600047B": "System.Decimal+DecCalc::VarDecDiv",
    "0600047C": "System.Decimal+DecCalc::VarDecMod",
    "0600047D": "System.Decimal+DecCalc::VarDecModFull",
    "0600047E": "System.Decimal+DecCalc::InternalRound",
    "06000462": "System.Decimal+DecCalc::Div64By32",
    "06000463": "System.Decimal+DecCalc::Div96By32",
    "06000464": "System.Decimal+DecCalc::Div96ByConst",
    "06000465": "System.Decimal+DecCalc::Unscale",
    "06000466": "System.Decimal+DecCalc::Div128By64",
    "06000467": "System.Decimal+DecCalc::Div96By64",
    "06000468": "System.Decimal+DecCalc::Div128By96",
    "06000469": "System.Decimal+DecCalc::IncreaseScale",
    "0600046A": "System.Decimal+DecCalc::IncreaseScale",
    "0600046B": "System.Decimal+DecCalc::IncreaseScale64",
    "0600046E": "System.Decimal+DecCalc::OverflowUnscale",
    "0600046F": "System.Decimal+DecCalc::SearchScale",
    "06000470": "System.Decimal+DecCalc::Add32To96",
    "06000474": "System.Decimal+DecCalc::VarDecCmpSub",
    "0600045C": "System.Decimal+DecCalc::get_UInt32Powers10",
    "0600045D": "System.Decimal+DecCalc::get_UInt64Powers10",
    "0600063A": "System.Math::BigMul",
    "0600063C": "System.Math::BigMul",
    "0600063D": "System.Math::BigMul",
    "0600063E": "System.Math::BigMul",
    "06000699": "System.Math::<BigMul>g__SoftwareFallback|49_0",
    "0600064C": "System.Math::DivRem",
    "0600064E": "System.Math::DivRem",
    "06001CD6": "System.ReadOnlySpan`1::.ctor",
    "06001CD9": "System.ReadOnlySpan`1::get_Item",
    "06002A7F": "System.ValueTuple`2::.ctor",
    "06002CEB": "System.Numerics.BitOperations::get_Log2DeBruijn",
    "06002CF5": "System.Numerics.BitOperations::LeadingZeroCount",
    "06002CFB": "System.Numerics.BitOperations::Log2SoftwareFallback",
    "06001B58": "System.Number::ThrowOverflowException",
    "060020B1": "System.SR::get_Argument_InvalidEnumValue",
    "06002147": "System.SR::get_ArgumentOutOfRange_DecimalRound",
    "060022E4": "System.SR::get_Overflow_Decimal",
}

DECIMAL_CALC_SOURCE = r"""using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

public static class Entry
{
    public static Guid Marker(Guid value) => value;

    private static int Bits(decimal value)
    {
        int[] w = decimal.GetBits(value);
        return unchecked((((w[0] * 31 + w[1]) * 31 + w[2]) * 31 + w[3]) ^ (w[3] >> 16));
    }

    private static int TextHash(string s)
    {
        int h = s.Length;
        for (int i = 0; i < s.Length; i++)
            h = unchecked(h * 131 + s[i]);
        return h;
    }

    public static int UnaryPlus(int x)
    {
        decimal a = x == 0 ? new decimal(0, 0, 0, true, 12)
            : x == 1 ? new decimal(1234500, 0, 0, false, 4)
            : new decimal(x, ~x, 77, x < 0, (byte)((uint)x % 29));
        return Bits(+a);
    }

    public static int AddOp(int x)
    {
        decimal a = x == 0 ? new decimal(0, 0, 0, true, 4)
            : x == 1 ? new decimal(123456789, 987654321, 55, false, 18)
            : x == -1 ? new decimal(-1, -1, -1, false, 28)
            : new decimal(x, ~x, 123, x < 0, 14);
        decimal b = x == 0 ? new decimal(0, 0, 0, false, 2)
            : x == 1 ? new decimal(111111111, 222222222, 44, false, 20)
            : x == -1 ? new decimal(5, 0, 0, false, 28)
            : new decimal(~x, x, 456, x > 0, 22);
        return Bits(a + b);
    }

    public static int AddNamed(int x)
    {
        decimal a = x == 0 ? new decimal(100, 0, 0, false, 2)
            : x == 1 ? new decimal(-1, -1, 0, false, 0)
            : new decimal(x, 777, 888, x < 0, 19);
        decimal b = x == 0 ? new decimal(2500, 0, 0, true, 4)
            : x == 1 ? new decimal(1, 0, 0, false, 10)
            : new decimal(~x, 333, 999, x >= 0, 7);
        return Bits(decimal.Add(a, b));
    }

    public static int SubOp(int x)
    {
        decimal a = x == 0 ? new decimal(0, 0, 0, false, 3)
            : x == 1 ? new decimal(50000, 0, 0, false, 4)
            : new decimal(x, ~x, 99, x < 0, 16);
        decimal b = x == 0 ? new decimal(0, 0, 0, true, 5)
            : x == 1 ? new decimal(500, 0, 0, false, 2)
            : new decimal(~x, 42, 101, x < 0, 24);
        return Bits(a - b);
    }

    public static int SubNamed(int x)
    {
        decimal a = new decimal(x, 12345, 67890, x < 0, 25);
        decimal b = new decimal(~x, 54321, 9876, x > 0, 11);
        return Bits(decimal.Subtract(a, b));
    }

    public static int IncDec(int x)
    {
        decimal a = x == 0 ? new decimal(0, 0, 0, true, 3)
            : new decimal(x, 17, 0, x < 0, 6);
        decimal b = new decimal(~x, 19, 0, x >= 0, 9);
        a++;
        b--;
        return Bits(a) ^ Bits(b);
    }

    public static int MulOp(int x)
    {
        decimal a = x == 0 ? new decimal(0, 0, 0, true, 15)
            : x == 1 ? new decimal(100000, 0, 0, false, 5)
            : x == -1 ? new decimal(-1, -1, 0, true, 20)
            : new decimal(x, ~x, 19, x < 0, 18);
        decimal b = x == 0 ? new decimal(123, 0, 0, false, 20)
            : x == 1 ? new decimal(25000, 0, 0, false, 4)
            : x == -1 ? new decimal(999999999, 1234567, 0, false, 19)
            : new decimal(~x, 314159, 7, x > 0, 17);
        return Bits(a * b);
    }

    public static int MulNamed(int x)
    {
        decimal a = x == 0 ? new decimal(123456789, 0, 0, false, 9)
            : x == 1 ? new decimal(1, 0, 0, false, 28)
            : x == -1 ? new decimal(123456789, 0, 0, false, 2)
            : new decimal(x, 999999, 3, x < 0, 14);
        decimal b = x == 0 ? new decimal(987654321, 0, 0, true, 9)
            : x == 1 ? new decimal(5, 0, 0, false, 20)
            : x == -1 ? new decimal(987654321, 123456789, 0, false, 3)
            : new decimal(~x, 777777, 2, x < 0, 15);
        return Bits(decimal.Multiply(a, b));
    }

    public static int DivOp(int x)
    {
        decimal a = x == 0 ? new decimal(1000, 0, 0, false, 3)
            : x == 1 ? new decimal(1, 0, 0, false, 0)
            : x == -1 ? new decimal(-1, -1, -1, true, 10)
            : new decimal(x, ~x, 77, x < 0, 12);
        decimal b = x == 0 ? new decimal(10, 0, 0, false, 1)
            : x == 1 ? new decimal(3, 0, 0, false, 0)
            : x == -1 ? new decimal(7, 13, 29, false, 5)
            : new decimal(1234567, x < 0 ? 98765 : 0, x == int.MaxValue ? 5 : 0, x < 0, 4);
        return Bits(a / b);
    }

    public static int DivNamed(int x)
    {
        decimal a = x == 0 ? new decimal(0, 0, 0, true, 6)
            : x == 1 ? new decimal(1000000000, 1000000000, 1000, false, 15)
            : new decimal(x, 444444, 555, x < 0, 17);
        decimal b = x == 0 ? new decimal(7, 0, 0, false, 2)
            : x == 1 ? new decimal(333333333, 777777777, 11, true, 8)
            : new decimal(99991, 88887, 3, x > 0, 6);
        return Bits(decimal.Divide(a, b));
    }

    public static int RemOp(int x)
    {
        decimal a = x == 0 ? new decimal(1000, 0, 0, true, 2)
            : x == 1 ? new decimal(123456789, 987654321, 55555, false, 25)
            : x == -1 ? new decimal(-1, -1, -1, true, 28)
            : new decimal(x, ~x, 1000, x < 0, 20);
        decimal b = x == 0 ? new decimal(300, 0, 0, false, 2)
            : x == 1 ? new decimal(777, 111, 2, false, 3)
            : x == -1 ? new decimal(123456789, 234567891, 3, false, 2)
            : new decimal(999999, 12345, x == int.MaxValue ? 1 : 0, x < 0, 5);
        return Bits(a % b);
    }

    public static int RemNamed(int x)
    {
        decimal a = new decimal(x, ~x, 8888, x < 0, 26);
        decimal b = new decimal(314159, 271828, 1, x > 0, 4);
        return Bits(decimal.Remainder(a, b));
    }

    public static int WideDivMod(int x)
    {
        decimal big = new decimal(-1, -1, -1, x < 0, 0);
        decimal d64 = new decimal(123456789, 987654321, 0, false, 28);
        decimal d96 = new decimal(123456789, 987654321, 7, false, 28);
        decimal r1 = decimal.Remainder(big, d64);
        decimal r2 = big % d96;
        decimal num = x < 0 ? -55459713759985036315480765235m : 55459713759985036315480765235m;
        decimal q1 = decimal.Divide(num, 7m);
        decimal p1 = new decimal(123456789, 0, 0, x < 0, 2) * new decimal(987654321, 123456789, 0, false, 3);
        return Bits(r1) ^ Bits(r2) ^ Bits(q1) ^ Bits(p1);
    }

    public static int TruncateBoth(int x)
    {
        decimal a = x == 0 ? new decimal(0, 0, 0, true, 12)
            : x == 1 ? new decimal(123456789, 987654321, 777, false, 15)
            : new decimal(x, ~x, 1234, x < 0, 14);
        return Bits(decimal.Truncate(a)) ^ Bits(Math.Truncate(a));
    }

    public static int FloorBoth(int x)
    {
        decimal a = x == 0 ? new decimal(1000, 0, 0, true, 3)
            : x == 1 ? new decimal(1001, 0, 0, true, 3)
            : x == -1 ? new decimal(123456789, 987654321, 777, true, 15)
            : new decimal(x, ~x, 42, x < 0, 12);
        return Bits(decimal.Floor(a)) ^ Bits(Math.Floor(a));
    }

    public static int CeilingBoth(int x)
    {
        decimal a = x == 0 ? new decimal(1000, 0, 0, false, 3)
            : x == 1 ? new decimal(1001, 0, 0, false, 3)
            : x == -1 ? new decimal(123456789, 987654321, 777, false, 15)
            : new decimal(x, ~x, 42, x < 0, 12);
        return Bits(decimal.Ceiling(a)) ^ Bits(Math.Ceiling(a));
    }

    public static int RoundDefault(int x)
    {
        decimal a = x == 0 ? new decimal(250, 0, 0, false, 2)
            : x == 1 ? new decimal(350, 0, 0, false, 2)
            : x == -1 ? new decimal(250000001, 0, 0, true, 8)
            : new decimal(x, 123456, 78, x < 0, 14);
        return Bits(decimal.Round(a)) ^ Bits(Math.Round(a));
    }

    public static int RoundDigits(int x)
    {
        decimal a = x == 0 ? new decimal(12345, 0, 0, false, 4)
            : x == 1 ? new decimal(-1, -1, 0, false, 12)
            : x == -1 ? new decimal(12500, 0, 0, true, 4)
            : new decimal(x, ~x, 999, x < 0, 20);
        int digits = x == 0 ? 6 : x == 1 ? 0 : x == -1 ? 1 : x < 0 ? 11 : 28;
        return Bits(decimal.Round(a, digits)) ^ Bits(Math.Round(a, digits));
    }

    public static int RoundMode(int x)
    {
        decimal a = new decimal(25 + (x & 3) * 10, 0, 0, x < 0, 1);
        MidpointRounding mode = (MidpointRounding)((uint)x % 5);
        return Bits(decimal.Round(a, mode)) ^ Bits(Math.Round(a, mode));
    }

    public static int RoundDigitsMode(int x)
    {
        decimal a = x == 0 ? new decimal(1999999999, 0, 0, false, 9)
            : new decimal(x, ~x, 321, x < 0, 16);
        int digits = x == 0 ? 2 : (int)((uint)x % 14);
        MidpointRounding mode = (MidpointRounding)((uint)(x + 2) % 5);
        return Bits(decimal.Round(a, digits, mode)) ^ Bits(Math.Round(a, digits, mode));
    }

    public static int OverflowRecover(int x)
    {
        int code = 0;
        try { code ^= Bits(decimal.MaxValue + (x < 0 ? 1m : 0.5m)); }
        catch (OverflowException) { code ^= 11; }
        try { code ^= Bits(decimal.Multiply(decimal.MaxValue, 2m)); }
        catch (OverflowException) { code ^= 23; }
        try { code ^= Bits(decimal.Divide(decimal.MaxValue, 0.1m)); }
        catch (OverflowException) { code ^= 37; }
        return code ^ Bits(decimal.Add(1.250m, (decimal)(x & 15)));
    }

    public static int DivZeroRecover(int x)
    {
        int code = 0;
        decimal z = new decimal(0, 0, 0, x < 0, 4);
        try { code ^= Bits(1m / z); }
        catch (DivideByZeroException) { code ^= 41; }
        try { code ^= Bits(decimal.Remainder(5m, z)); }
        catch (DivideByZeroException) { code ^= 59; }
        return code ^ Bits(decimal.Divide(7m, 2m)) ^ Bits(decimal.Remainder(7.50m, 2m));
    }

    public static int RoundErrorRecover(int x)
    {
        int code = 0;
        try { code ^= Bits(decimal.Round(1.25m, x < 0 ? -1 : 29)); }
        catch (ArgumentOutOfRangeException e) { code ^= e.ParamName == "decimals" ? 71 : 1; }
        try { code ^= Bits(Math.Round(1.25m, 1, (MidpointRounding)9)); }
        catch (ArgumentException e) { code ^= e.ParamName == "mode" ? 83 : 2; }
        return code ^ Bits(Math.Round(2.55m, 1, MidpointRounding.AwayFromZero));
    }

    public static int ExceptionMessages(int x)
    {
        int h = 0;
        decimal max = decimal.MaxValue;
        decimal z = new decimal(0, 0, 0, x < 0, 2);
        try { h ^= Bits(max + (x < 0 ? 1m : 0.5m)); }
        catch (OverflowException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message)); }
        try { h ^= Bits(1m / z); }
        catch (DivideByZeroException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message)); }
        try { h ^= Bits(decimal.Round(1.25m, x < 0 ? -1 : 29)); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message) ^ TextHash(e.ParamName ?? "")); }
        try { h ^= Bits(Math.Round(1.25m, 1, (MidpointRounding)(x < 0 ? -3 : 9))); }
        catch (ArgumentException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message) ^ TextHash(e.ParamName ?? "")); }
        return h;
    }

    private static void EmitMutationOffsets()
    {
        using var fs = File.OpenRead(typeof(Entry).Module.FullyQualifiedName);
        using var pe = new PEReader(fs);
        var mr = pe.GetMetadataReader();
        foreach (var h in mr.AssemblyReferences)
        {
            if (mr.GetString(mr.GetAssemblyReference(h).Name) != "System.Runtime") continue;
            int off = pe.PEHeaders.MetadataStartOffset + mr.GetTableMetadataOffset(TableIndex.AssemblyRef)
                      + (MetadataTokens.GetRowNumber(h) - 1) * mr.GetTableRowSize(TableIndex.AssemblyRef);
            Console.Error.WriteLine($"runtime_ver\t{off}");
        }
        foreach (var h in mr.TypeReferences)
        {
            var tr = mr.GetTypeReference(h);
            if (mr.GetString(tr.Namespace) == "System" && mr.GetString(tr.Name) == "Guid")
                Console.Error.WriteLine($"guid_coded\t{(MetadataTokens.GetRowNumber(h) << 2) | 1}");
        }
        foreach (var h in mr.MemberReferences)
        {
            var m = mr.GetMemberReference(h);
            if (mr.GetString(m.Name) != "Add") continue;
            var off = pe.PEHeaders.MetadataStartOffset + mr.GetHeapMetadataOffset(HeapIndex.Blob)
                      + MetadataTokens.GetHeapOffset(m.Signature);
            Console.Error.WriteLine($"add_blob\t{off}\t{Convert.ToHexString(mr.GetBlobBytes(m.Signature))}");
            break;
        }
        using var cfs = File.OpenRead(typeof(decimal).Assembly.Location);
        using var cpe = new PEReader(cfs);
        var cmr = cpe.GetMetadataReader();
        int verOff = cpe.PEHeaders.MetadataStartOffset + cmr.GetTableMetadataOffset(TableIndex.Assembly) + 4;
        Console.Error.WriteLine($"core_ver\t{verOff}");
        int flBase = cpe.PEHeaders.MetadataStartOffset + cmr.GetTableMetadataOffset(TableIndex.FieldLayout);
        int flSize = cmr.GetTableRowSize(TableIndex.FieldLayout);
        int uhiRow = 0;
        foreach (var fh in cmr.FieldDefinitions)
        {
            var fd = cmr.GetFieldDefinition(fh);
            if (cmr.GetString(fd.Name) == "uhi") { uhiRow = MetadataTokens.GetRowNumber(fh); break; }
        }
        int rowCount = cmr.GetTableRowCount(TableIndex.FieldLayout);
        for (int r = 1; r <= rowCount; r++)
        {
            int pos = flBase + (r - 1) * flSize;
            cfs.Position = pos;
            byte[] buf = new byte[flSize];
            cfs.ReadExactly(buf);
            int offVal = BitConverter.ToInt32(buf, 0);
            int fieldVal = flSize == 6 ? BitConverter.ToUInt16(buf, 4) : BitConverter.ToInt32(buf, 4);
            if (fieldVal == uhiRow && offVal == 4)
            {
                Console.Error.WriteLine($"core_uhi_off\t{pos}");
                break;
            }
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
        EmitMutationOffsets();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            UnaryPlus, AddOp, AddNamed, SubOp, SubNamed, IncDec,
            MulOp, MulNamed, DivOp, DivNamed, RemOp, RemNamed, WideDivMod,
            TruncateBoth, FloorBoth, CeilingBoth,
            RoundDefault, RoundDigits, RoundMode, RoundDigitsMode,
            OverflowRecover, DivZeroRecover, RoundErrorRecover, ExceptionMessages
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
"""

UNARY_PLUS_SOURCE = r"""using System;

public static class Entry
{
    public static int DirectPlus(int x)
    {
        decimal a = x == 0 ? new decimal(0, 0, 0, true, 12)
            : x == 1 ? new decimal(1234500, 0, 0, false, 4)
            : new decimal(x, ~x, 77, x < 0, (byte)((uint)x % 29));
        a--;
        int[] w = decimal.GetBits(a);
        return unchecked((((w[0] * 31 + w[1]) * 31 + w[2]) * 31 + w[3]) ^ (w[3] >> 16));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\tDirectPlus\t" + string.Join("\t", Array.ConvertAll(inputs, DirectPlus)));
    }
}
"""


def run_oracle(dll):
    results = []
    for tiered in ("1", "0"):
        env = os.environ.copy()
        env["DOTNET_TieredCompilation"] = tiered
        proc = subprocess.run(
            ["dotnet", "exec", "--fx-version", "10.0.14", dll],
            capture_output=True, timeout=120, check=True, env=env,
        )
        results.append((proc.stdout, proc.stderr))
    require(results[0][0] == results[1][0], "tiered vs non-tiered oracle disagreement")
    return results[0]


def parse_oracle(raw):
    rows = {}
    for line in raw.decode("ascii").splitlines():
        owner, name, *vals = line.split("\t")
        require(owner == "Entry" and len(vals) == len(INPUTS) and name not in rows, "bad oracle row")
        rows[name] = [int(v) for v in vals]
    return rows


def check_load_refusal(hosts, out, label, libs, caller, cases):
    dispatch = out / (label + ".dispatch.tsv")
    managed = out / (label + ".managed.tsv")
    logs = []
    for host in ("priority_plain", "bcl_audit_host"):
        traces = [dispatch, managed] if host == "bcl_audit_host" else []
        proc = subprocess.run(
            [hosts / (host + ".exe"), *args(libs), caller, cases, *traces],
            capture_output=True, timeout=120,
        )
        log = proc.stdout + proc.stderr
        (out / (label + "." + host + ".log")).write_bytes(log)
        require(proc.returncode == 1 and b"load failed status=3" in log, label + " expected load refusal")
        logs.append(log)
    require(logs[0] == logs[1], label + " host mismatch on load refusal")
    require(not any(p.exists() and p.stat().st_size for p in (dispatch, managed)),
            label + " executed after load refusal")


def check_pre_exec_refusal(hosts, out, label, libs, caller, selected):
    observed, trace, managed = invoke(hosts, out, label, libs, caller, selected)
    events = [line.split("\t") for line in managed.read_text(encoding="utf-8").splitlines()]
    require(not trace and not events, label + " executed before pre-exec refusal")
    for name, wanted in selected.items():
        actual = [observed[name, x] for x in INPUTS]
        require(actual == answers(name, wanted, "reject"), f"{label}/{name}: expected status=5, got {actual}")


def verify(hosts, fx_dir, out, baseline=None):
    facade, core = [fx_dir / name for name in IMAGES]
    for path in (facade, core):
        require(digest(path) == IMAGES[path.name], "wrong runtime image " + path.name)
    out.mkdir(parents=True)

    proj = "<OutputType>Exe</OutputType>" + PROJECT
    caller = build(out / "caller", "DecimalCalc", DECIMAL_CALC_SOURCE, proj)
    stdout, stderr = run_oracle(caller)
    err_lines = stderr.decode("utf-8").splitlines()
    require(digest(Path(err_lines[0])) == CORE, "oracle loaded wrong CoreLib")
    meta = {k: vals for k, *vals in (line.split("\t") for line in err_lines[1:])}
    rows = parse_oracle(stdout)
    (out / "oracle.tsv").write_bytes(stdout)
    require(len(rows) == 24, f"expected 24 entries, got {len(rows)}")
    print(f"ORACLE DecimalCalc.dll sha256={digest(caller)} methods={len(rows)} rows={len(rows) * 5}")

    # Optional baseline check on frozenNY19
    if baseline:
        b_obs, b_trace, b_managed = invoke(baseline, out, "baseline", [facade, core], caller, rows)
        b_fails = [name for name, wanted in rows.items()
                   if [b_obs[name, x] for x in INPUTS] != [(v, 0) for v in wanted]]
        b_native = Counter(r[3] for r in b_trace if r[2] == "100C7" and r[3] in LEGACY_OPS)
        require("RoundErrorRecover" in b_fails and "ExceptionMessages" in b_fails and sum(b_native.values()) > 0,
                f"baseline did not reproduce failures/native path: fails={b_fails} native={b_native}")
        print(f"BASELINE repro confirmed: failed_entries={b_fails} legacy_100C7_calls={sum(b_native.values())}")

    # 1. Positive dual-host in registered [Runtime, CoreLib] and reverse [CoreLib, Runtime] orders
    traces_by_order = {}
    for label, libs in (("registered", [facade, core]), ("reverse", [core, facade])):
        obs, trace, managed = invoke(hosts, out, label, libs, caller, rows)
        for name, wanted in rows.items():
            require([obs[name, x] for x in INPUTS] == [(v, 0) for v in wanted], f"{label}/{name} mismatch")
        native_legacy = [r for r in trace if r[2] == "100C7" and r[3] in LEGACY_OPS]
        require(not native_legacy, f"{label}: unexpected legacy 100C7 ops: {native_legacy[:5]}")
        managed_bytes = managed.read_bytes()
        dispatch_bytes = (out / (label + ".dispatch.tsv")).read_bytes()
        traces_by_order[label] = (dispatch_bytes, managed_bytes)
        events = [line.split("\t") for line in managed_bytes.decode("utf-8").splitlines()]
        frames = list(parse_events(events))
        entered = Counter()
        services = Counter()
        throws = 0
        for fr in frames:
            require(isinstance(fr, LinkedFrame), "expected typed frame")
            for ev in fr.events():
                if ev.event == "enter":
                    entered[ev.row[6]] += 1
                elif ev.event == "service":
                    services[ev.row[6]] += 1
                elif ev.event == "throw":
                    throws += 1
        missing_roots = [f"{k} ({v})" for k, v in EXPECTED_ROOTS_MAIN.items() if entered[k] == 0]
        require(not missing_roots, f"{label}: missing public roots: {missing_roots}")
        missing_int = [f"{k} ({v})" for k, v in REQUIRED_INTERNAL_IL.items() if entered[k] == 0]
        require(not missing_int, f"{label}: missing internal IL methods: {missing_int}")
        require(entered["06000451"] == 1, f"{label}: Decimal..cctor ran {entered['06000451']} times (expected 1)")
        require(entered["06000480"] == 1, f"{label}: DecCalc..cctor ran {entered['06000480']} times (expected 1)")
        require(entered["06000481"] == 8, f"{label}: PowerOvfl..ctor ran {entered['06000481']} times (expected 8)")
        require(throws > 0, f"{label}: expected CoreLib throw events")
        print(f"PASS {label}: {len(rows) * 5} rows/host, 0 legacy ops, "
              f"roots={len(frames)}, managed_lines={len(events)}, distinct_IL={len(entered)}, "
              f"services={sum(services.values())}, throws={throws}")

    require(traces_by_order["registered"] == traces_by_order["reverse"],
            "registered and reverse load orders produced different audit traces")

    # 2. Fixture 2: op_UnaryPlus (27th public declaration, 060003E6)
    up_src = build(out / "unary_plus", "UnaryPlus", UNARY_PLUS_SOURCE, proj)
    up_bytes = bytearray(up_src.read_bytes())
    idx = up_bytes.find(b"op_Decrement")
    require(idx >= 0 and up_bytes.find(b"op_Decrement", idx + 1) < 0, "expected unique op_Decrement MemberRef")
    up_bytes[idx:idx + 12] = b"op_UnaryPlus"
    up_dir = out / "unary_plus_direct"
    up_dir.mkdir(parents=True, exist_ok=True)
    up_dll = up_dir / "UnaryPlus.dll"
    up_dll.write_bytes(up_bytes)
    (up_dir / "UnaryPlus.runtimeconfig.json").write_bytes(up_src.with_suffix(".runtimeconfig.json").read_bytes())
    up_out, _ = run_oracle(up_dll)
    up_rows = parse_oracle(up_out)
    up_obs, up_trace, up_managed = invoke(hosts, out, "unary_plus", [facade, core], up_dll, up_rows)
    require([up_obs["DirectPlus", x] for x in INPUTS] == [(v, 0) for v in up_rows["DirectPlus"]],
            "op_UnaryPlus result mismatch")
    require(not any(r[2] == "100C7" and r[3] == "00000014" for r in up_trace), "op_UnaryPlus hit native 100C7")
    up_frames = list(parse_events([l.split("\t") for l in up_managed.read_text(encoding="utf-8").splitlines()]))
    up_enters = Counter(ev.row[6] for fr in up_frames for ev in fr.events() if ev.event == "enter")
    require(up_enters["060003E6"] == 5, f"expected 5 op_UnaryPlus entries, got {up_enters}")
    print(f"PASS op_UnaryPlus (060003E6): 5 rows/host, 0 legacy ops, entered=5")

    # 3. Refusal & tampering matrix
    sample = {k: rows[k] for k in ("AddNamed", "RoundDigitsMode")}
    for label, libs in (
        ("no-core", [facade]),
        ("no-facade", [core]),
        ("duplicate-runtime", [facade, facade, core]),
        ("duplicate-core", [facade, core, core]),
    ):
        check_pre_exec_refusal(hosts, out, label, libs, caller, sample)
        print(f"PASS refusal {label}: 10 rows/host pre-exec status=5, 0 trace/managed events")

    # Caller mutations
    ver_off = int(meta["runtime_ver"][0])
    bad_ver = bytearray(caller.read_bytes())
    require(bad_ver[ver_off:ver_off + 2] == b"\x0a\x00", "unexpected caller System.Runtime version")
    bad_ver[ver_off:ver_off + 2] = b"\x0b\x00"
    bad_ver_dll = out / "caller_bad_runtime_ver.dll"
    bad_ver_dll.write_bytes(bad_ver)
    check_pre_exec_refusal(hosts, out, "caller-bad-runtime-ver", [facade, core], bad_ver_dll, sample)
    print("PASS refusal caller-bad-runtime-ver: 10 rows/host pre-exec status=5, 0 trace/managed events")

    blob_off = int(meta["add_blob"][0])
    blob_hex = bytes.fromhex(meta["add_blob"][1])
    guid_coded = int(meta["guid_coded"][0])
    require(guid_coded < 128 and blob_hex[:3] == b"\x00\x02\x11", "unexpected Add MemberRef blob")
    bad_sig = bytearray(caller.read_bytes())
    require(bad_sig[blob_off + 1:blob_off + 1 + len(blob_hex)] == blob_hex, "Add blob drift")
    # Replace the last Decimal TypeRef byte with Guid TypeRef coded index
    mutated_blob = bytearray(blob_hex)
    mutated_blob[-1] = guid_coded
    bad_sig[blob_off + 1:blob_off + 1 + len(blob_hex)] = mutated_blob
    bad_sig_dll = out / "caller_tampered_add_param.dll"
    bad_sig_dll.write_bytes(bad_sig)
    check_pre_exec_refusal(hosts, out, "caller-tampered-add-param", [facade, core], bad_sig_dll,
                           {"AddNamed": rows["AddNamed"]})
    print("PASS refusal caller-tampered-add-param: 5 rows/host pre-exec status=5, 0 trace/managed events")

    # CoreLib mutations (load-level or bind-level refusal, zero execution)
    sample_tsv = out / "sample.tsv"
    sample_tsv.write_text("".join(f"Entry\t{k}\t" + "\t".join(map(str, v)) + "\n" for k, v in sample.items()),
                          encoding="ascii")
    core_ver_off = int(meta["core_ver"][0])
    bad_core_ver = bytearray(core.read_bytes())
    require(bad_core_ver[core_ver_off:core_ver_off + 2] == b"\x0a\x00", "unexpected CoreLib version")
    bad_core_ver[core_ver_off:core_ver_off + 2] = b"\x0b\x00"
    bad_core_ver_dll = out / "core_bad_ver.dll"
    bad_core_ver_dll.write_bytes(bad_core_ver)
    check_load_refusal(hosts, out, "core-bad-ver", [facade, bad_core_ver_dll], caller, sample_tsv)
    print("PASS refusal core-bad-ver: load refused status=3, 0 trace/managed events")

    uhi_off = int(meta["core_uhi_off"][0])
    bad_core_off = bytearray(core.read_bytes())
    require(struct.unpack_from("<I", bad_core_off, uhi_off)[0] == 4, "unexpected DecCalc.uhi offset")
    struct.pack_into("<I", bad_core_off, uhi_off, 5)
    bad_core_off_dll = out / "core_bad_uhi_offset.dll"
    bad_core_off_dll.write_bytes(bad_core_off)
    check_pre_exec_refusal(hosts, out, "core-bad-uhi-offset", [facade, bad_core_off_dll], caller, sample)
    require("invalid CoreLib Decimal field offset" in
            (out / "core-bad-uhi-offset.bcl_audit_host.log").read_text(encoding="utf-8"),
            "core-bad-uhi-offset missing expected layout refusal diagnostic")
    print("PASS refusal core-bad-uhi-offset: 10 rows/host bind refused status=5 (invalid field offset), 0 trace/managed events")

    # 4. Bare-load standalone control (no framework DLLs -> standalone execution intact, 0 managed events;
    #    OverflowRecover uses Decimal.MaxValue/op_Implicit(int) which already require CoreLib, and
    #    RoundErrorRecover/ExceptionMessages assert CoreLib SR ParamName/Message).
    bare_rows = {k: v for k, v in rows.items()
                 if k not in ("OverflowRecover", "RoundErrorRecover", "ExceptionMessages")}
    bare_obs, _, bare_managed = invoke(hosts, out, "bare_load", [], caller, bare_rows)
    for name, wanted in bare_rows.items():
        require([bare_obs[name, x] for x in INPUTS] == [(v, 0) for v in wanted], f"bare_load/{name} mismatch")
    require(not bare_managed.read_text(encoding="utf-8").strip(), "bare_load unexpectedly entered managed code")
    print(f"PASS bare-load control: {len(bare_rows) * 5} rows/host, 0 managed events")

    # 5. Same-context exception recovery order (faulting entries FIRST, then full arithmetic/rounding)
    rec_order = [
        "OverflowRecover", "DivZeroRecover", "RoundErrorRecover", "ExceptionMessages",
        "AddOp", "SubOp", "IncDec", "MulOp", "DivOp", "RemOp", "WideDivMod", "RoundDigitsMode",
    ]
    rec_rows = {k: rows[k] for k in rec_order}
    rec_obs, rec_trace, rec_managed = invoke(hosts, out, "recovery", [facade, core], caller, rec_rows)
    for name, wanted in rec_rows.items():
        require([rec_obs[name, x] for x in INPUTS] == [(v, 0) for v in wanted], f"recovery/{name} mismatch")
    require(not any(r[2] == "100C7" and r[3] in LEGACY_OPS for r in rec_trace), "recovery hit legacy 100C7")
    rec_frames = list(parse_events([l.split("\t") for l in rec_managed.read_text(encoding="utf-8").splitlines()]))
    require(len(rec_frames) > 0, "recovery missing managed frames")
    print(f"PASS same-context recovery: {len(rec_rows) * 5} rows/host, 0 legacy ops, roots={len(rec_frames)}")
    print("ALL DECIMAL CALC CHECKS PASSED!")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(),
           opts.baseline.resolve() if opts.baseline else None)
