namespace Nova.Tests;

public static class VolatileFields
{
    private sealed class Cell
    {
        public volatile int Number;
        public volatile object Link;
    }

    private static volatile Cell saved;
    private static volatile int flag;

    public static int Publish(int value)
    {
        Cell first = new Cell();
        first.Number = value;
        Cell second = new Cell();
        second.Link = first;
        saved = second;
        flag = 1;
        System.GC.Collect();
        return flag;
    }

    public static int Consume(int fallback)
    {
        if (flag == 0)
            return fallback;
        System.GC.Collect();
        Cell result = (Cell)saved.Link;
        saved = null;
        flag = 0;
        return result.Number;
    }
}
