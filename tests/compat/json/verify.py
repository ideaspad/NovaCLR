"""Compare the native single-buffer reader with .NET 10 System.Text.Json."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import random
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
SEED = 47010


def cases():
    for document in (
        "", " ", "\t\n\r", "null", "true", "false", "[]", "{}", " [ ]\t", " 0\n",
        "[]{}", "null null", "[1,]", '{"a":1,}', "1/2", "1:", "\ufeff{}", "1,",
        "[}", "{]", "{,}", "[,,]", "[1 2]", "[1,", "[1,\n ", "[1 ,", '{"a":}',
        '{"a" : true , "a": [null, false, 1.09E-8] }', "/*x*/{}", "//a\ntrue",
        '{"💬":\r\n 1,\r\n"b":false\n}', '{"💬" 1}', '"语🙂"', '"\\u0000"',
        r'"\b\f\n\r\t\"\\/\\u\ud800\udc00\uDBFF\uDFFF"', r'"\uD800"', r'"\udc00"',
        r'"\ud800\u00FF"', r'"\ud800\\uDC00"', r'"\ud800\ud800"', r'"\u12ZZ"',
        r'"\u007f\u0080\u07ff\u0800\uffff"', r'{"a\u1234":1,"b":2}', r'"\x20"',
        '[1,\r\n{"x":true, "y":\n#}]', '[1,\r2 \t,}', "truE", "nullx", "false0",
    ):
        yield 0, document.encode()
    for number in ("0", "-0", "00", "01.2", "-01", "-", "+2", ".3", "0.", "1.0e-",
                   "1.e2", "7e", "0E+9", "-6.4e-008", "1e999", "-1e-999", "NaN",
                   "Infinity", "1a", "1", "123.456", "18446744073709551616",
                   "9223372036854775807", "9223372036854775808", "-9223372036854775809",
                   "-9223372036854775808", "18446744073709551615", "9" * 2048):
        for pattern in ("{}", "[{}]", "[{}", "{{\"x\":{}}}"):
            yield 0, pattern.format(number).encode()
    for malformed in (b"\xff", b"\xc0\x80", b"\xed\xa0\x80", b"\xf4\x90\x80\x80",
                      b"\xe0\x80\x80", b"\xf0\x9f", b"\xe3\x80", b"\x80"):
        yield 0, b'"' + malformed + b'"'
        yield 0, b'{"' + malformed + b'\\t":1}'
    for byte in range(256):
        c = bytes([byte])
        for prefix, suffix in ((b'"', b'"'), (b'"\\', b'"'), (b"[1", b"]"), (b"", b"")):
            yield 0, prefix + c + suffix
    for limit in (0, 1, 2, 31, 32, 63, 64, 65, 128, 256):
        for depth in ((limit or 64) - 1, limit or 64, (limit or 64) + 1):
            yield limit, b"[" * depth + b"true" + b"]" * depth
            yield limit, b'{"x":' * depth + b"null" + b"}" * depth
    rng = random.Random(SEED)
    for _ in range(150):
        value = [rng.randrange(-2**68, 2**68), rng.uniform(-1e30, 1e30),
                 {"语🙂": [None, True, False, "x\r\n\t\"/\\\x00"]}]
        data = json.dumps(value, ensure_ascii=rng.choice([True, False]),
                          indent=rng.choice([None, 2])).encode()
        yield 0, data
        yield 0, data[:rng.randrange(len(data))]
        for _ in range(5):
            pos = rng.randrange(len(data))
            yield 0, data[:pos] + bytes([rng.randrange(256)]) + data[pos + 1:]
    for data in (b'{"a\\t" : [true,false,null,"x\\u0123", -1.0E-3]}', b'["a", 1,\n "b"]'):
        for end in range(len(data)):
            yield 0, data[:end]


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def verify(native, work):
    for filename in ("Reference.cs", "Reference.csproj"):
        shutil.copyfile(HERE / filename, work / filename)
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env["DOTNET_NOLOGO"] = "1"
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  timeout=30, text=True).strip()
    if not sdk.startswith("10.0."):
        raise RuntimeError(f"expected .NET 10 SDK, got {sdk}")
    subprocess.run(["dotnet", "build", "Reference.csproj", "-c", "Release", "-v:q",
                    "-p:NuGetAudit=false", "-m:2", "--disable-build-servers"],
                   cwd=work, env=env, check=True, timeout=220)
    reference = work / "bin" / "Release" / "net10.0" / "Reference.dll"
    rows = [f"{depth} {data.hex()}\n" for depth, data in dict.fromkeys(cases())]
    payload = "".join(rows).encode("ascii")
    (work / "cases.txt").write_bytes(payload)
    print(f"SDK {sdk}, seed {SEED}, cases {len(rows)}")
    for file in (native, reference, work / "cases.txt"):
        print(file.name, digest(file))

    def run(command, name):
        result = subprocess.run(command, input=payload, cwd=work, env=env, timeout=40,
                                stdout=subprocess.PIPE, check=True)
        output = work / name
        output.write_bytes(result.stdout)
        lines = result.stdout.decode("ascii").splitlines()
        if len(lines) != len(rows):
            raise RuntimeError(f"{name} returned {len(lines)} rows instead of {len(rows)}")
        print(name, digest(output))
        return lines

    expected = run(["dotnet", str(reference)], "reference.txt")
    actual = run([str(native)], "native.txt")
    failures = 0
    for i, (want, got) in enumerate(zip(expected, actual, strict=True)):
        if want != got:
            failures += 1
            if failures <= 12:
                print(f"case {i + 1} {rows[i].strip()[:160]}\n.NET {want[-240:]}\nC++  {got[-240:]}")
    if failures:
        raise RuntimeError(f"{failures} JSON differences")
    errors = sum("error," in line for line in expected)
    tokens = sum(line.count("|") for line in expected)
    print(f"matched {len(rows)} documents, {errors} syntax errors, {tokens} tokens")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--output", type=Path, help="new directory for inputs and traces")
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True, exist_ok=False)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-json-"))
    try:
        verify(args.native.resolve(), work)
    except BaseException:
        print("retained traces", work)
        raise
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
