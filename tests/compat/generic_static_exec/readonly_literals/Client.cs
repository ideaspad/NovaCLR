extern alias other;
using System;
using System.Runtime.CompilerServices;
using Shared;
using Peer = other::Shared;

public static class Guest
{
    public static int Inline(int x) => x + Fields.Inline * 100 + Peer.Fields.Inline;
    public static int Starts(int x) => Counter.Starts * 100 + Peer.Counter.Starts;
    public static int Attempts(int x) => Counter.Attempts;
    public static int Left(int x) => Fields.Frozen + x;
    public static int Right(int x) => Peer.Fields.Frozen + x;
    public static int Combined(int x) => (int)(Fields.Limit >> 32) + (int)Peer.Fields.Limit + x;
    public static int Labels(int x) => Fields.Label.Length * 10 + Peer.Fields.Label.Length;
    public static int Next(int x) => Revision.Next + x;
    public static int Narrow(int x) =>
        Fields.SignedByte + Fields.UnsignedByte * 100 + Fields.SignedWord + Fields.UnsignedWord * 1000;
    public static int Unsigned(int x) => (int)(Peer.Fields.Unsigned >> 4) + (Peer.Fields.Flag ? 1 : 0);
    public static int PeerNumber(int x) => Peer.Revision.Number + x;
    public static int PeerAttempts(int x) => Peer.Counter.Attempts;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Null(int x) => Revision.Empty == null ? x : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Put(int x)
    {
        Revision.Mutable = x;
        return Revision.Mutable;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Number(int x) => Revision.Number + x;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Wide(int x) => (int)(Revision.Wide >> 32) + x;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Label(int x) => Revision.Label.Length + x;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Marker(int x) => Revision.Marker + x;

    private static int Observe(in int value) => value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Address(int x) => Observe(in Revision.Number) + x;

    public static int Catch(int x)
    {
        try { return Number(x); }
        catch (MissingFieldException) { return -123 - x; }
    }
}
