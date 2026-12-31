using System;
using Unrelated;

class Reference {
    static void Main() {
        Console.WriteLine("method,input,result");
        foreach (var name in new[] { "Empty", "Assigned", "Chosen", "Rebound", "Reset", "Mixed", "FrameAddress", "StaticAddress", "ObjectAddress" }) {
            var target = (Func<int,int>)typeof(Exercises).GetMethod(name).CreateDelegate(typeof(Func<int,int>));
            foreach (var input in new[] { 13, -9 }) Console.WriteLine($"{name},{input},{target(input)}");
        }
    }
}
