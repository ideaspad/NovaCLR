using System;
using System.Threading;

namespace InitialMessage;
public static class Cases
{
    public static int DefaultMemory(int x) => new OutOfMemoryException().HResult ^ x;
    public static int NullMemory(int x) => new OutOfMemoryException(null).HResult ^ x;
    public static int ExplicitMemory(int x) => new OutOfMemoryException("message").HResult ^ x;
    public static int EmptyMemory(int x) => new OutOfMemoryException("").HResult ^ x;
    public static int LowMemory(int x) => new InsufficientMemoryException().HResult ^ x;
    public static int Interrupted(int x) => new ThreadInterruptedException().HResult ^ x;
    public static int MemoryLength(int x) => new OutOfMemoryException().Message.Length + x;
    public static int InterruptedLength(int x) => new ThreadInterruptedException().Message.Length + x;
    public static int Arithmetic(int x) => x + 1;
}
