using Sample;

public static class Entry
{
    public static int Plain(int x) => Derived.Step(x);
    public static int Generic(int x) => Derived.Echo<int>(x);
    public static int ClosedPlain(int x) => Closed<int>.Step(x);
    public static int ClosedGeneric(int x) => Closed<int>.Echo<int>(x);
    public static int Nearest(int x) => Derived.Shadow(x);
    public static int Reordered(int x) => Projected<uint, int>.Project(x);
    public static int FixedBase(int x) => Fixed.Project(x);
    public static int HiddenStart(int x) => Hidden.Step(x);
    public static int HiddenMember(int x) => Restricted.PrivateStep(x);
    public static int ForeignBase(int x) => Foreign.OtherStep(x);
    public static int Missing(int x) => Derived.Gone(x);
    public static int Control(int x) => Derived.Local(x);

    private static int Inner<T>(int x) => unchecked(Closed<T>.Step(x) + Fixed.Project(x));
    public static int Through(int x) => unchecked(Inner<int>(x) + Inner<uint>(x));
    public static int NeighborControl(int x) => OutsideBase.OtherStep(x);
    public static int InheritedRead(int x) => StaticChild.Read(x);
}
