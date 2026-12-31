using System;
using System.Threading;

namespace Nova.Tests;

public static class MemoryCases
{
    public static int Unapproved(int value) =>
        System.Runtime.CompilerServices.Unsafe.IsNullRef(ref value) ? 1 : 0;

    private sealed class Cell
    {
        public int Number;
        public long Wide;
        public object Reference;
        public Cell Next;
        public volatile int Flag;
    }

    public static int VolatileField(int value)
    {
        Cell cell = new Cell();
        cell.Number = value;
        cell.Flag = 1;
        return cell.Flag == 1 ? cell.Number : -1;
    }

    public static int Ordered(int value)
    {
        Cell cell = new Cell();
        Volatile.Write(ref cell.Number, value);
        return Volatile.Read(ref cell.Number);
    }

    public static int OrderedObject(int value)
    {
        Cell cell = new Cell();
        object item = new object();
        Volatile.Write(ref cell.Reference, item);
        object old = Volatile.Read(ref cell.Reference);
        Volatile.Write(ref cell.Reference, null);
        GC.Collect();
        return old == item && cell.Reference == null ? value : -1;
    }

    public static int OrderedWide(int value)
    {
        Cell cell = new Cell();
        Volatile.Write(ref cell.Wide, value);
        return (int)Volatile.Read(ref cell.Wide);
    }

    public static int ReplaceWide(int value)
    {
        Cell cell = new Cell();
        Interlocked.Exchange(ref cell.Wide, value);
        return (int)Interlocked.CompareExchange(ref cell.Wide, 17L, value);
    }

    public static int Replace(int value)
    {
        Cell cell = new Cell();
        int initial = Interlocked.Exchange(ref cell.Number, value);
        int first = Interlocked.CompareExchange(ref cell.Number, 71, value);
        int second = Interlocked.CompareExchange(ref cell.Number, 72, value);
        Interlocked.MemoryBarrier();
        return initial == 0 && first == value && second == 71 && cell.Number == 71 ? 1 : 0;
    }

    public static int Count(int value)
    {
        int count = value;
        int after = Interlocked.Add(ref count, 7);
        return count == after ? after : 0;
    }

    public static int ForgedView(int value)
    {
        Cell item = new Cell();
        ref object wrong = ref System.Runtime.CompilerServices.Unsafe.As<Cell, object>(ref item);
        Interlocked.Exchange(ref wrong, new object());
        return value;
    }

    public static int Mismatch(int value)
    {
        Cell holder = new Cell();
        Cell attempted = new Cell();
        Cell old = Interlocked.CompareExchange(ref holder.Next, attempted, attempted);
        GC.Collect();
        return old == null && holder.Next == null ? value : -1;
    }

    public static int ReturnOld(int value)
    {
        Cell holder = new Cell();
        holder.Next = new Cell();
        holder.Next.Number = value;
        Cell old = Interlocked.Exchange(ref holder.Next, null);
        GC.Collect();
        return holder.Next == null ? old.Number : -1;
    }

    public static int ForgedIntegerView(int input)
    {
        uint bits = unchecked((uint)input);
        ref int wrong = ref System.Runtime.CompilerServices.Unsafe.As<uint, int>(ref bits);
        return Interlocked.Add(ref wrong, 1);
    }

    public static int Unsigned(int value)
    {
        uint bits = unchecked((uint)value);
        uint old = Interlocked.CompareExchange(ref bits, 9u, unchecked((uint)value));
        uint miss = Interlocked.CompareExchange(ref bits, 7u, 3u);
        uint lower = Interlocked.Decrement(ref bits);
        uint next = Interlocked.Add(ref bits, 5u);
        uint swap = Interlocked.Exchange(ref bits, 1u);
        return old == unchecked((uint)value) && miss == 9u && lower == 8u && next == 13u &&
               swap == 13u && bits == 1u ? value : -1;
    }

    public static int UnsignedWide(int value)
    {
        ulong bits = ulong.MaxValue;
        ulong old = Interlocked.CompareExchange(ref bits, 0ul, ulong.MaxValue);
        ulong lower = Interlocked.Decrement(ref bits);
        ulong next = Interlocked.Add(ref bits, 5ul);
        ulong swap = Interlocked.Exchange(ref bits, 1ul);
        return old == ulong.MaxValue && lower == ulong.MaxValue && next == 4ul &&
               swap == 4ul && bits == 1ul ? value : -1;
    }

    public static int CompareCells(int value)
    {
        Cell cell = new Cell();
        Cell first = new Cell();
        first.Number = value;
        Cell other = new Cell();
        cell.Next = first;
        Cell old = Interlocked.CompareExchange(ref cell.Next, other, first);
        Cell rejected = Interlocked.CompareExchange(ref cell.Next, new Cell(), first);
        GC.Collect();
        return old.Number == value && rejected == other && cell.Next == other ? value : -1;
    }

    public static int Objects(int value)
    {
        Cell cell = new Cell();
        object original = new object();
        cell.Reference = original;
        object replacement = new object();
        object first = Interlocked.CompareExchange(ref cell.Reference, replacement, original);
        object second = Interlocked.CompareExchange(ref cell.Reference, new object(), original);
        object last = Interlocked.Exchange(ref cell.Reference, null);
        GC.Collect();
        return first == original && second == replacement && last == replacement &&
               cell.Reference == null ? value : -1;
    }
}
