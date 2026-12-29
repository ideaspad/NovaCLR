using System;
using System.Runtime.CompilerServices;
using Base;
using First;
using Peer = Second.Holder;

public static class Guest
{
    private static WeakReference watch;

    public static int Runs(int x) => Counter.Runs * 1000 + Counter.Trace;

    public static int FirstRead(int x) => Peer.Copy.Length + x;
    public static int Snapshot(int x) => Vault.Snapshot.Length + (ReferenceEquals(Vault.Snapshot, Peer.Copy) ? 100 : 0);
    public static int SameCurrent(int x) => ReferenceEquals(watch.Target, Holder.Current) ? 1 : 0;
    public static int Aliases(int x) =>
        (ReferenceEquals(Peer.Copy, Leaf.Seed) ? 1 : 0) +
        (ReferenceEquals(Peer.Alias, Holder.Copy) ? 2 : 0) +
        (ReferenceEquals(Holder.Alias, Holder.Copy) ? 4 : 0) +
        (ReferenceEquals(Holder.Local, Peer.Local) ? 8 : 0) +
        (ReferenceEquals(Holder.Copy, Leaf.Distinct) ? 16 : 0) +
        (ReferenceEquals(Holder.Stable, "shared-literal") ? 32 : 0) +
        (Holder.Empty == null ? 64 : 0);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Observe(int x)
    {
        watch = new WeakReference(Holder.Copy);
        Holder.Current = null;
        Leaf.Active = null;
        return x;
    }

    public static int Collect(int x)
    {
        GC.Collect();
        return watch.IsAlive ? 1 : 0;
    }

    public static int Same(int x) => ReferenceEquals(watch.Target, Peer.Copy) ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Temporary(int x)
    {
        Holder.Current = new string('k', 9);
        watch = new WeakReference(Holder.Current);
        return ReferenceEquals(Holder.Current, Peer.Local) ? 1 : 0;
    }

    public static int Drop(int x)
    {
        Holder.Current = null;
        return x;
    }
}
