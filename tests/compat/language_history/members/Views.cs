public static class MeterViews
{
    extension(in Meter source)
    {
        public ref readonly int ReadCount => ref source.Writes;
        public int Snapshot => source.Level;
    }

    extension<T>(ref T item) where T : struct
    {
        public T Exchange(T next)
        {
            var old = item;
            item = next;
            return old;
        }
    }

    extension(ref Meter meter)
    {
        public ref int CountSlot => ref meter.Writes;
        public ref Meter Alias => ref meter;

        public int Offset
        {
            get => meter.Level - meter.Writes;
            set => meter.Level += value;
        }

        public void Shift(int delta) => meter += delta;
    }

    extension(Meter copy)
    {
        public int Preview(int delta)
        {
            copy += delta;
            return 10 * copy.Level + copy.Writes;
        }
    }

    extension(Meter)
    {
        public static Meter Start(int seed) => new Meter(seed);
    }
}
