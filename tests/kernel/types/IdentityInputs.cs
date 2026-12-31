extern alias L;
extern alias R;
using A = L::Shapes;
using B = R::Shapes;

public static class IdentityInputs
{
    public static void Shape(
        A.Point a, B.Point b, A.Marker c, B.Marker d, A.Cell<int> e, A.Cell<uint> f,
        A.Cell<A.Point> g, A.Cell<B.Point> h, A.Cell<A.Marker> i, A.Cell<B.Marker> j,
        A.Box<int>.Leaf<string> k, A.Box<int>.Leaf<object> l, A.Box<uint>.Leaf<string> m,
        B.Box<int>.Leaf<string> n, A.Box<int>.Leaf<string> o, A.Handler<string> p,
        A.Handler<object> q, B.Handler<string> r, A.Handler<string> s,
        A.Cell<A.Box<int>.Leaf<string>[]> t, A.Cell<A.Box<int>.Leaf<string>[]> u,
        int[] v, uint[] w, int[][] x, A.Marker[] y, B.Marker[] z, A.Marker[][] aa,
        string ab, object ac, int ad, uint ae, int[] af, B.Cell<int> ag,
        A.Handler<A.Cell<int>[]> ah, A.Handler<A.Cell<uint>[]> ai, A.IImported aj)
    {
    }
}
