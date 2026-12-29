public static partial class Language14
{
    private delegate void Update(scoped ref int x, in int step, out int copy, ref readonly int cap);

    public static int LambdaModifiers()
    {
        Update update = (scoped ref x, in step, out copy, ref readonly cap) =>
        {
            copy = x;
            x = x + step > cap ? cap : x + step;
        };
        int value = 3, delta = 10, limit = 8;
        update(ref value, in delta, out int before, in limit);
        return before * 10 + value;
    }
}
