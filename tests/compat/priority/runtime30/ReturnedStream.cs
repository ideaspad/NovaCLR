public static class StreamCases
{
    private static System.IO.Stream MakeStream() => new System.IO.MemoryStream();

    public static int ReturnedStream(int x) => MakeStream().CanRead ? x : 0;
}
