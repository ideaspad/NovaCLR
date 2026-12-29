using System;
using System.Reflection;

[assembly: AssemblyVersion("1.0.0.0")]

namespace Factory;

public class Order
{
    public static Type Expected() => typeof(Depot.Parcel.Receipt);
}
