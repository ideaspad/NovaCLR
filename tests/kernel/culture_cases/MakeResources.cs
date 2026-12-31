using System.Resources;

internal static class MakeResources
{
    private static void Main()
    {
        // Distinguish missing folders from a parent lookup for only one key.
        foreach (string culture in new[] { "", "zh", "zh-Hans", "fr" })
        {
            string suffix = culture == "" ? "" : "." + culture;
            using var writer = new ResourceWriter("Labels" + suffix + ".resources");
            writer.AddResource("origin", culture == "" ? "invariant" : culture);
            if (culture != "zh-Hans") writer.AddResource("inherited", "via-" + culture);
            if (culture == "") writer.AddResource("root", "shared");
        }
    }
}
