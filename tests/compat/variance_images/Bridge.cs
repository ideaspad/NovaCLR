using Wire;

namespace Bridge;

public class Peer : ISource<string>, ISink<object>
{
    private readonly string _value;
    public Peer(string value) => _value = value;
    public string Read() => _value;
    public int Submit(object value) => value == null ? 167 : -71;
    public virtual int Sample(int x) => Step(x - 7) * 3;
    public virtual int Step(int x) => x + 151;
}
