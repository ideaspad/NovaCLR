using System;

public static class ObserverCases
{
    sealed class Sink : IObserver<int>
    {
        public int State;
        public void OnNext(int value) => State = unchecked(State * 31 + value);
        public void OnError(Exception error) => State ^= error == null ? 91 : 17;
        public void OnCompleted() => State = unchecked(State + 7);
    }

    sealed class ExplicitSink : IObserver<int>
    {
        public int State;
        public void OnNext(int value) => State = 0;
        void IObserver<int>.OnNext(int value) => State = unchecked(State - value);
        void IObserver<int>.OnError(Exception error) => State += error == null ? 13 : 43;
        void IObserver<int>.OnCompleted() => State ^= 127;
    }

    sealed class Source : IObservable<int>, IDisposable
    {
        private IObserver<int> sink;
        public IDisposable Subscribe(IObserver<int> observer)
        {
            if (observer == null) throw new ArgumentNullException();
            sink = observer;
            sink.OnNext(5);
            return this;
        }

        public void Send(int value)
        {
            if (sink != null) sink.OnNext(value);
        }

        public void Finish()
        {
            if (sink != null) sink.OnCompleted();
        }

        void IDisposable.Dispose() => sink = null;
    }

    static void Notify(IObserver<int> observer, int value)
    {
        observer.OnNext(value);
        observer.OnNext(3);
        observer.OnError(value < 0 ? null : new Exception());
        observer.OnCompleted();
    }

    public static int Implicit(int x)
    {
        var sink = new Sink();
        Notify(sink, x);
        return sink.State;
    }

    public static int Explicit(int x)
    {
        var sink = new ExplicitSink();
        Notify(sink, x);
        return sink.State;
    }

    public static int Subscribe(int x)
    {
        var source = new Source();
        var sink = new Sink();
        IObservable<int> observable = source;
        IDisposable subscription = observable.Subscribe(sink);
        GC.Collect();
        source.Send(x);
        source.Finish();
        subscription.Dispose();
        source.Send(41);
        return sink.State;
    }

    public static int NullObserver(int x)
    {
        IObservable<int> source = new Source();
        try { source.Subscribe(null); return 0; }
        catch (ArgumentNullException) { return x ^ 17; }
    }

    public static int NullReceiver(int x)
    {
        try { Notify(null, x); return 0; }
        catch (NullReferenceException) { return x ^ 23; }
    }
}
