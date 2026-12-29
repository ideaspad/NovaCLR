using System;
using System.IO;
using System.Reflection;
using System.Runtime.Loader;

public static class Entry
{
    private const string Name = "EntryIdentity";
    private const string Full = Name + ", Version=2.10.20.30, Culture=neutral, PublicKeyToken=null";
    private const int ByText = 0;
    private const int ByName = 1;
    private const int ByContext = 2;

    private static int Lookup(int x, int route, string request)
    {
        var entry = Assembly.GetExecutingAssembly();
        int flags = 0;
        try
        {
            Assembly selected;
            if (route == ByText)
                selected = Assembly.Load(request);
            else if (route == ByName)
                selected = Assembly.Load(new AssemblyName(request));
            else
                selected = AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName(request));

            if (selected == entry) flags |= 1;
            if (selected.FullName == Full && selected.GetName().FullName == Full) flags |= 2;
            if (AssemblyLoadContext.GetLoadContext(selected) == AssemblyLoadContext.Default) flags |= 4;
        }
        catch (FileNotFoundException) { flags |= 8; }
        catch (FileLoadException) { flags |= 16; }

        // Recheck both names after each request, including after a miss.
        if (Assembly.Load(Name) == entry) flags |= 32;
        if (AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName(Full)) == entry) flags |= 64;
        return x ^ flags;
    }

    /*METHODS*/

    private static void Write(string name, Func<int, int> invoke)
    {
        Console.Write("Entry\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + invoke(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        /*CALLS*/
    }
}
