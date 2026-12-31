using System;
using Unrelated;
class Reference {
    static void Main() {
        Console.WriteLine("method,input,result");
        foreach (var name in new[] { "Null", "Cell", "Local", "Same", "Conditional", "Object", "Exchange", "Bad" }) {
            var target = (Func<int,int>)typeof(Exercises).GetMethod(name).CreateDelegate(typeof(Func<int,int>));
            foreach (var input in new[] { 13, -9 }) {
                try { Console.WriteLine($"{name},{input},{target(input)}"); }
                catch (NullReferenceException) { Console.WriteLine($"{name},{input},NullReferenceException"); }
            }
        }
    }
}
