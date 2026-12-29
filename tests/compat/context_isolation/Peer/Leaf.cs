namespace Linked;

public static class Leaf
{
    // Same declaration and token as linked/Leaf, visibly different code.
    public static int Evaluate(int x) => checked(x * -5 + 17);
}
