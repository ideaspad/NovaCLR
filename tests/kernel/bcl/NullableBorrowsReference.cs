using System;
using Unrelated;

class Reference {
    static void Main(string[] args) {
        string[] methods = {
            "Read", "Objects", "Forward", "Second", "Local", "Immediate",
            "BadResult", "WrongBranch", "Stale", "Sink", "Different", "Foreign",
            "Write", "ReadItem", "WriteItem", "DirectWrite", "Restricted",
            "FieldRead", "FieldWrite", "FieldObject", "FieldCatch", "ExternalField", "ExternalWrite",
            "AddressZero", "AddressNext", "AddressPass", "AddressReturn", "AddressLocal",
            "AddressView", "AddressControlled", "AddressObject", "AddressNested", "AddressOrder",
            "AddressChoice", "AddressReadChoice", "AddressCallee", "AddressRelay", "AddressStable",
            "Cycle", "RestrictedAlias"
        };
        var owner = typeof(Exercises);
        if (args.Length != 0) {
            owner = typeof(TwinUse);
            methods = new[] { "Left", "Unsigned", "Right", "Plain", "LeftAddress",
                              "UnsignedAddress", "RightAddress", "LeftRelay", "UnsignedRelay", "RightRelay" };
        }
        Console.WriteLine("method,input,result");
        foreach (var name in methods) {
            var target = (Func<int,int>)owner.GetMethod(name).CreateDelegate(typeof(Func<int,int>));
            foreach (var input in new[] { 13, -9, 0 }) {
                try { Console.WriteLine($"{name},{input},{target(input)}"); }
                catch (NullReferenceException) { Console.WriteLine($"{name},{input},NullReferenceException"); }
            }
        }
    }
}
