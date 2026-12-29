using System.Security.Cryptography;
using System.Text;

// RFC 6234 section 8.5. Each long boundary message consists of fourteen
// successive windows of four or eight letters, starting with 'a' to 'n'.
static string Boundary(int width) => string.Concat(
    Enumerable.Range(0, 14).Select(i => "abcdefghijklmnopqrstuvwxyz".Substring(i, width)));

string[] inputs = ["", "abc", Boundary(4), Boundary(8), new string('a', 1_000_000)];
var algorithms = new[] { HashAlgorithmName.SHA256, HashAlgorithmName.SHA384, HashAlgorithmName.SHA512 };
var abc = new Dictionary<HashAlgorithmName, string>
{
    [HashAlgorithmName.SHA256] = "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD",
    [HashAlgorithmName.SHA384] = "CB00753F45A35E8BB5A03D699AC65007272C32AB0EDED163" +
                               "1A8B605A43FF5BED8086072BA1E7CC2358BAECA134C825A7",
    [HashAlgorithmName.SHA512] = "DDAF35A193617ABACC417349AE20413112E6FA4E89A97EA2" +
                               "0A9EEEE64B55D39A2192992A274FC1A836BA3C23A3FEEBBD" +
                               "454D4423643CE80E2A9AC94FA54CA49F"
};
var records = new List<string>();
foreach (var name in algorithms)
{
    using var stream = IncrementalHash.CreateHash(name);
    int size = stream.HashLengthInBytes;
    for (int i = 0; i < inputs.Length; ++i)
    {
        var bytes = Encoding.ASCII.GetBytes(inputs[i]);
        var digest = name == HashAlgorithmName.SHA256 ? SHA256.HashData(bytes) :
                     name == HashAlgorithmName.SHA384 ? SHA384.HashData(bytes) : SHA512.HashData(bytes);
        if (inputs[i] == "abc" && Convert.ToHexString(digest) != abc[name])
            throw new InvalidDataException("RFC 6234 answer mismatch");
        var small = Enumerable.Repeat((byte)0xA5, size - 1).ToArray();
        int written;
        bool ok = name == HashAlgorithmName.SHA256 ? SHA256.TryHashData(bytes, small, out written) :
                  name == HashAlgorithmName.SHA384 ? SHA384.TryHashData(bytes, small, out written) :
                  SHA512.TryHashData(bytes, small, out written);
        if (ok || written != 0)
            throw new InvalidDataException("unexpected TryHashData outcome");
        int cut = bytes.Length / 2;
        stream.AppendData(bytes.AsSpan(0, cut));
        var prefix = stream.GetCurrentHash();
        stream.AppendData(bytes.AsSpan(cut));
        if (stream.TryGetCurrentHash(small, out written) || written != 0 ||
            stream.TryGetHashAndReset(small, out written) || written != 0 ||
            small.Any(b => b != 0xA5) ||
            !stream.GetCurrentHash().SequenceEqual(digest) ||
            !stream.GetHashAndReset().SequenceEqual(digest))
            throw new InvalidDataException("unexpected IncrementalHash outcome");
        records.Add($"{name.Name} {i} {bytes.Length} {Convert.ToHexString(prefix)} {Convert.ToHexString(digest)}");
    }
    stream.Dispose();
    stream.Dispose();
    try
    {
        stream.GetHashAndReset();
        throw new InvalidDataException("disposed hash succeeded");
    }
    catch (ObjectDisposedException)
    {
        records.Add($"{name.Name} disposed");
    }
}
File.WriteAllLines(args.Single(), records);
Console.WriteLine($"Microsoft .NET {Environment.Version} SHA-2: {records.Count} public vector and lifecycle records");
