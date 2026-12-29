using System;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Relay
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Replay(int x)
    {
        try { return Origin.Start(x); }
        catch (Exception e)
        {
            Edi saved = Edi.Capture(e);
            try { return Origin.Restore(saved); }
            catch (Exception first)
            {
                if (e != first) return -12;
                Edi again = Edi.Capture(first);
                try { return Origin.Replace(first); }
                catch (Exception second)
                {
                    if (second != e) return -20;
                    if (x == 1) return Origin.Restore(saved);
                    if (x == 0) return Origin.Restore(again);
                    if (x == -1) throw;
                }
                throw;
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Retarget(int x)
    {
        try { return Origin.Start(x); }
        catch (Exception e)
        {
            Edi saved = Edi.Capture(e);
            try { return Origin.Restore(saved); }
            catch (Exception same) when (same == saved.SourceException)
            {
                try { return Origin.Replace(same); }
                finally
                {
                    if (x == 0) Origin.Restore(saved);
                    if (x < 0) Origin.Swallow(same);
                }
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Filter(int x)
    {
        try { return Origin.Start(x); }
        catch (Exception e)
        {
            Edi saved = Edi.Capture(e);
            try { return Origin.Restore(saved); }
            catch (Exception current) when (current == e && Origin.Swallow(current) != 0)
            {
                if (x == 0) return Origin.Restore(saved);
                if (x == 1) return Origin.Wrap(e);
                throw;
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int EscapingFilter(int x)
    {
        try { return Origin.Start(x); }
        catch (Exception e)
        {
            Edi saved = Edi.Capture(e);
            try { return Origin.Restore(saved); }
            catch (Exception alias) when (alias == e && Origin.Replace(alias) != 0)
            {
                return -31;
            }
            catch (Exception same)
            {
                if (same != saved.SourceException) return -32;
                if (x == 0) return Origin.Restore(saved);
                if (x == 1) return Origin.Wrap(same);
                throw;
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int End(int x)
    {
        try { return Origin.Start(x); }
        catch (Exception e)
        {
            Edi saved = Edi.Capture(e);
            try
            {
                try { return Origin.Restore(saved); }
                catch (Exception same) when (same == e && x < 0) { throw; }
                finally
                {
                    if (x == 0) Origin.Replace(e);
                    if (x == 1) Origin.Restore(saved);
                    if (x == -1) Origin.Swallow(e);
                }
            }
            catch (Exception active)
            {
                if (active != saved.SourceException) return -40;
                if (x == int.MinValue) return Origin.Wrap(active);
                throw;
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Carry(Edi saved, int x)
    {
        try
        {
            try { return Origin.Restore(saved); }
            catch (Exception e) when (e == saved.SourceException && x <= 0)
            {
                if (x == 0) return Origin.Replace(e);
                throw;
            }
            finally
            {
                if (x == 1) Origin.Wrap(saved.SourceException);
                if (x == int.MinValue) Origin.Restore(saved);
            }
        }
        catch (Exception last)
        {
            if (last != saved.SourceException) return -63;
            if (x == 0) return Origin.Restore(saved);
            throw;
        }
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ObserveCurrent(Exception e, int x)
    {
        try { return Origin.Replace(e); }
        catch(Exception same)
        {
            try { return Origin.Swallow(same); }
            finally { if (x != 0) Origin.Wrap(same); }
        }
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int StackNow(Exception e, int x)
    {
        try
        {
            Edi.SetCurrentStackTrace(e);
            return Origin.Restore(Edi.Capture(e));
        }
        finally
        {
            if (x != 0) Origin.Wrap(e);
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int PlainLeave(Exception e)
    {
        try { return Origin.Swallow(e); }
        finally { Origin.Wrap(e); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Exceptional(Exception e)
    {
        try { return Origin.Replace(e); }
        finally { Origin.Wrap(e); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CatchOnly(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught) { return Origin.Wrap(caught); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CatchReturn(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught)
        {
            try { return 17; }
            finally { Origin.Wrap(caught); }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CatchReplace(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught)
        {
            try { return Origin.Replace(caught); }
            finally { Origin.Wrap(caught); }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CatchThrow(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught)
        {
            try { return Origin.Swallow(caught); }
            finally
            {
                // Explicit throw resets the same object. The bare rethrow control preserves it.
                Exception alias = caught;
                throw alias;
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int TwoCleanup(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught)
        {
            try
            {
                try { return Origin.Swallow(caught); }
                finally { Origin.Wrap(caught); }
            }
            finally { Origin.Wrap(caught); }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Guarded(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught) when (caught == e)
        {
            try { return Origin.Swallow(caught); }
            finally { Origin.Wrap(caught); }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CatchNested(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception seen)
        {
            try { return Origin.Replace(seen); }
            catch (Exception caught)
            {
                try { return Origin.Swallow(caught); }
                finally { Origin.Wrap(caught); }
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ThrowOwn(Exception e)
    {
        try { return 42; }
        finally { throw e; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CatchFirst(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception seen)
        {
            try { return Origin.Swallow(seen); }
            finally { Origin.Replace(seen); }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Double(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught)
        {
            try { return Origin.Swallow(caught); }
            finally
            {
                try { Origin.Swallow(caught); }
                finally { Origin.Wrap(caught); }
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CatchCaller(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught)
        {
            try { return Origin.Swallow(caught); }
            finally
            {
                try { Origin.Wrap(caught); }
                catch (Exception) { throw; }
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CaptureLeave(Exception e)
    {
        try { return Origin.Replace(e); }
        catch (Exception caught)
        {
            try { return 9; }
            finally { Origin.Restore(Edi.Capture(caught)); }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CaptureInside(Exception e, int x)
    {
        Edi saved = null;
        try { if (x == 99) return 12; }
        finally
        {
            try { Origin.Replace(e); }
            catch (Exception same) when (same == e)
            {
                saved = Edi.Capture(same);
            }
        }
        return Origin.Restore(saved);
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ExternalFilter(Exception e, int x)
    {
        Edi saved = null;
        try
        {
            try { return x; }
            finally { Origin.Replace(e); }
        }
        catch (Exception same) when ((saved = Edi.Capture(same)) == null) { return -101; }
        catch (Exception other)
        {
            if (other != saved.SourceException) return -102;
            if (x < 0) throw;
            return Origin.Restore(saved);
        }
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Remote(Exception e, Exception provider)
    {
        Edi.SetRemoteStackTrace(e, provider.Source);
        return Origin.Restore(Edi.Capture(e));
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CurrentTwice(Exception e)
    {
        Edi.SetCurrentStackTrace(e);
        Edi.SetCurrentStackTrace(e);
        return 50;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int RemoteTwice(Exception e, Exception provider)
    {
        Edi.SetRemoteStackTrace(e, provider.Source);
        Edi.SetRemoteStackTrace(e, provider.Source);
        return 51;
    }
}
