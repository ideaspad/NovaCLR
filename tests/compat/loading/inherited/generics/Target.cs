namespace Chain;

public class Fixed : Mid<int, uint> { }
public class Projected<A, B> : Mid<B, A> { }
public class Erased<T> : Drop<T> { }
public class Restricted<T> : Drop<T> where T : class { }
public class Direct
{
    public static int Control(int value) => value ^ 53;
}
