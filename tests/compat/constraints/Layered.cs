using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;

namespace Layered
{
    public class Signal : EventArgs { }
    public class Pulse : Signal { }
    public class PrivateSignal : Signal { private PrivateSignal() { } }
    public class Reporter<T> : Progress<T> { }
    public class Handler<T> : Reporter<EventHandler<T>> where T : allows ref struct { }
    public class Batch<T> : Handler<T[]> { }
    public class Route<T, U> : Reporter<EventHandler<U, T>> { }
    public class Map<T, U> : Reporter<Func<U, T>> { }
    public class Nested<T> : Reporter<IProgress<EventHandler<T>>> { }
    public interface IChannel<out T> : IProgress<EventHandler<T>> { }
    public interface INotice<in T> : ISource<EventHandler<T>> { }

    public static class Gates
    {
        public static void Default<T>() where T : new() { }
        public static void SignalType<T>() where T : EventArgs, new() { }
        public static void Concrete<T, U>() where T : Progress<EventHandler<U>>, new() where U : allows ref struct { }
        public static void View<T, U>() where T : IProgress<EventHandler<U>> where U : allows ref struct { }
    }

    internal static class Cases
    {
        internal static void Compare(string path)
        {
            Type[] types = [
                typeof(Handler<Signal>), typeof(Handler<Pulse>), typeof(Handler<int>), typeof(Handler<StackData>),
                typeof(Reporter<EventHandler<Pulse>>), typeof(Progress<EventHandler<Pulse>>),
                typeof(Progress<EventHandler<Signal>>), typeof(IProgress<EventHandler<Signal>>),
                typeof(IProgress<EventHandler<Pulse>>), typeof(IProgress<EventHandler<EventArgs>>),
                typeof(IProgress<EventHandler<int>>), typeof(IProgress<EventHandler<StackData>>),
                typeof(Batch<Pulse>), typeof(IProgress<EventHandler<Signal[]>>), typeof(IProgress<EventHandler<Pulse[]>>),
                typeof(IChannel<Pulse>), typeof(IChannel<Signal>), typeof(INotice<Signal>),
                typeof(ISource<EventHandler<Pulse>>), typeof(ISource<EventHandler<object>>),
                typeof(Route<Pulse, Child>), typeof(IProgress<EventHandler<Child, Signal>>),
                typeof(IProgress<EventHandler<Parent, Signal>>), typeof(IProgress<EventHandler<Parent, Pulse>>),
                typeof(Map<Signal, Child>), typeof(IProgress<Func<Parent, Pulse>>), typeof(IProgress<Func<Child, EventArgs>>),
                typeof(Nested<Signal>), typeof(IProgress<IProgress<EventHandler<Pulse>>>),
                typeof(IProgress<IProgress<EventHandler<EventArgs>>>), typeof(Progress<Signal>), typeof(Progress<Pulse>),
                typeof(IProgress<Signal>), typeof(IProgress<Pulse>), typeof(IProgress<object>),
                typeof(EventHandler<Child, Pulse>), typeof(EventHandler<Parent, Signal>), typeof(EventHandler<object, EventArgs>),
                typeof(EventHandler<Child, Signal>), typeof(EventHandler<StackData, Signal>), typeof(EventHandler<Parent, StackData>),
                typeof(EventHandler<Signal>), typeof(EventHandler<Pulse>), typeof(EventHandler<int>), typeof(EventHandler<object>),
                typeof(EventHandler<StackData>), typeof(EventHandler), typeof(AsyncCallback), typeof(Action<Signal>),
                typeof(Delegate), typeof(MulticastDelegate), typeof(ICloneable), typeof(EventArgs),
                typeof(Signal), typeof(Pulse), typeof(PrivateSignal), typeof(object),
                typeof(Other.EventHandler<Signal>), typeof(Other.Progress<Pulse>)
            ];
            if (new HashSet<Type>(types).Count != 59) throw new InvalidDataException();
            var references = FrameworkVariance.References();
            var relation = typeof(Variants).GetMethod(nameof(Variants.Variant))!;
            var create = typeof(Gates).GetMethod(nameof(Gates.Default))!;
            var signal = typeof(Gates).GetMethod(nameof(Gates.SignalType))!;
            var concrete = typeof(Gates).GetMethod(nameof(Gates.Concrete))!;
            var view = typeof(Gates).GetMethod(nameof(Gates.View))!;
            Type[] targets = [typeof(Signal), typeof(Pulse), typeof(EventArgs), typeof(object), typeof(int), typeof(StackData)];
            using var output = new StreamWriter(path);
            void Record(MethodInfo method, params Type[] args)
            {
                bool pass = true;
                try { method.MakeGenericMethod(args); }
                catch (ArgumentException) { pass = false; }
                if (method == relation && args[1].IsAssignableFrom(args[0]) != pass)
                    throw new InvalidDataException($"{args[0]} -> {args[1]}");
                output.Write($"{method.MetadataToken} 0 {args.Length} {(pass ? 1 : 0)}");
                foreach (var arg in args) Program.Encode(output, arg, references);
                output.WriteLine();
            }
            foreach (var type in types)
            {
                foreach (var to in types) Record(relation, type, to);
                Record(create, type);
                Record(signal, type);
                foreach (var target in targets)
                {
                    Record(concrete, type, target);
                    Record(view, type, target);
                }
            }
        }
    }
}

namespace Other
{
    public delegate void EventHandler<in T>(object sender, T arg);
    public class Progress<T> { }
}

// The existing metadata loader mutates each initially invariant slot and
// compares the resulting declaration with a separate .NET load context.
namespace VarianceCases
{
    public interface Report<T> { Progress<T> Create(); }
    public interface RelayReport<T> { IProgress<EventHandler<T>> Create(); }
    public interface HandlerResult<T, U> { EventHandler<T, U> Create(); }
    public interface ForwardReport<T, U> : IProgress<EventHandler<T, U>> { }
    public delegate IProgress<EventHandler<T>> Completion<T>();
}
