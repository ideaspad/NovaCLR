// Microsoft reference only. No NovaCLR execution is inferred from these checks.
namespace FamilyCases;

internal static class Probes
{
    internal static void Run()
    {
        new Clone().Check();
        new Samples().Check();
        new Buffer().Check();
        new Reader().Check();
        new Writer().Check();
        new Binary().Check();
        new Component().Check();
        new Entries().Check();
        new Entries(7).CheckCapacity();
        new Map().Check();
        new View().Check();
    }

    private sealed class Clone
    {
        private readonly object marker = new();
        internal void Check()
        {
            var other = (Clone)MemberwiseClone();
            if (other == this || other.marker != marker)
                throw new InvalidOperationException("clone identity");
        }
    }

    private sealed class Samples() : Random(17)
    {
        internal void Check()
        {
            double sample = base.Sample();
            if (!(sample >= 0 && sample < 1) || sample != new Random(17).NextDouble())
                throw new InvalidOperationException("seeded sample");
        }
    }

    private sealed class Buffer : MemoryStream
    {
        internal void Check()
        {
            ValidateBufferArguments([], 0, 0);
            ValidateCopyToArguments(this, 1);
            try
            {
                ValidateBufferArguments([], 0, 1);
                throw new InvalidOperationException("accepted an invalid range");
            }
            catch (ArgumentOutOfRangeException) { }
            try
            {
                ValidateCopyToArguments(this, 0);
                throw new InvalidOperationException("accepted an empty buffer");
            }
            catch (ArgumentOutOfRangeException) { }
            base.Dispose(true);
            if (CanRead || CanWrite)
                throw new InvalidOperationException("memory stream still open");
        }
    }

    private sealed class Reader() : StringReader("abc")
    {
        internal void Check()
        {
            base.Dispose(true);
            try
            {
                Read();
                throw new InvalidOperationException("reader still open");
            }
            catch (ObjectDisposedException) { }
        }
    }

    private sealed class Writer() : StringWriter()
    {
        internal void Check()
        {
            NewLine = "\r\n";
            if (new string(CoreNewLine) != NewLine)
                throw new InvalidOperationException("writer newline");
            base.Dispose(true);
            try
            {
                Write('x');
                throw new InvalidOperationException("writer still open");
            }
            catch (ObjectDisposedException) { }
        }
    }

    private sealed class Binary : BinaryWriter
    {
        internal void Check()
        {
            if (OutStream != Stream.Null)
                throw new InvalidOperationException("binary target");
            var target = new MemoryStream();
            OutStream = target;
            base.Dispose(true);
            if (target.CanWrite)
                throw new InvalidOperationException("binary stream still open");
        }
    }

    private sealed class Component : System.ComponentModel.Component
    {
        internal void Check()
        {
            if (!CanRaiseEvents || DesignMode || Events != Events || GetService(typeof(string)) != null)
                throw new InvalidOperationException("unsited component");
            int disposed = 0;
            Disposed += (_, _) => ++disposed;
            base.Dispose(true);
            if (disposed != 1)
                throw new InvalidOperationException("disposal notification");
        }
    }

    private sealed class Entries : System.Collections.CollectionBase
    {
        internal Entries() { }
        internal Entries(int capacity) : base(capacity) { }
        private string trace = "";

        protected override void OnInsert(int index, object? value)
        {
            base.OnInsert(index, value);
            trace += $"insert:{index}:{Count} ";
        }

        protected override void OnInsertComplete(int index, object? value)
        {
            base.OnInsertComplete(index, value);
            trace += $"done:{index}:{Count} ";
            if (Equals(value, "rollback"))
                throw new ArithmeticException();
        }

        internal void CheckCapacity()
        {
            if (InnerList.Capacity != 7 || List.Count != 0)
                throw new InvalidOperationException("capacity");
        }

        internal void Check()
        {
            try
            {
                base.OnValidate(null!);
                throw new InvalidOperationException("null item accepted");
            }
            catch (ArgumentNullException) { }
            List.Add("keep");
            try
            {
                List.Add("rollback");
                throw new InvalidOperationException("missing rollback");
            }
            catch (ArithmeticException) { }
            if (InnerList.Count != 1 || !Equals(InnerList[0], "keep") ||
                trace != "insert:0:0 done:0:1 insert:1:1 done:1:2 ")
                throw new InvalidOperationException("collection notification or rollback");
        }
    }

    private sealed class Map : System.Collections.DictionaryBase
    {
        private int reads;
        protected override object? OnGet(object key, object? currentValue)
        {
            ++reads;
            return base.OnGet(key, currentValue);
        }

        internal void Check()
        {
            var marker = new object();
            Dictionary["key"] = marker;
            if (InnerHashtable["key"] != marker || Dictionary["key"] != marker ||
                Dictionary["missing"] != null || reads != 2)
                throw new InvalidOperationException("dictionary getter");
        }
    }

    private sealed class View : System.Collections.ReadOnlyCollectionBase
    {
        internal void Check()
        {
            InnerList.Add(6);
            var copy = new int[1];
            ((System.Collections.ICollection)this).CopyTo(copy, 0);
            if (Count != 1 || copy[0] != 6)
                throw new InvalidOperationException("read-only list");
        }
    }
}
