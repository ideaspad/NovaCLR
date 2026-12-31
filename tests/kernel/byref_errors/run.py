"""Check default ref fields, exception search and committed effects on a single installed SDK."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
FRAMEWORK = ('System.Private.CoreLib.dll', 'System.Runtime.dll', 'System.Collections.dll')
PINNED = {
    '+': '549ff0ee8e9ba40788c9212b1621a7c82b2c7cefb18b690b04e819b8c75d67ac',
    '-': '138eff6b3b0e3351d4b532b9f1f2f8f499abf57f762b7e843d40889ee4995320',
}
RETURNED = {
    '+': '694d36be0afea9b9a94b59e98939050e9146cc101ba03da936ae30baa207fc3a',
    '-': '79d40efc563bc61c29d5070d75c8df74a790dd0ced5d3083dfa5685074212f27',
}


def require(test, message):
    if not test:
        raise RuntimeError(message)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def save(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


def run(folder, name, command, data=None):
    args = [str(c) for c in command]
    proc = subprocess.run(args, cwd=folder, input=data, capture_output=True, timeout=180)
    (folder / (name + '.out')).write_bytes(proc.stdout)
    (folder / (name + '.err')).write_bytes(proc.stderr)
    save(folder / (name + '.json'), dict(command=args, code=proc.returncode))
    require(proc.returncode == 0, f'{name} failed with exit {proc.returncode} in {folder}')
    return proc.stdout.decode('utf-8-sig').splitlines()


def verify_public(expected, actual):
    require(len(actual) == len(expected), 'C11 row count')
    origin = None
    for item, line in zip(expected, actual, strict=True):
        name, arg, answer = item.split(',')
        cols = line.split('\t')
        require(len(cols) == 15 and cols[:3] == ['NullableLocation.Cases::' + name, arg, 'invoke'],
                f'unexpected request or stage {line}')
        if answer != 'NullReferenceException':
            require(cols[3:5] == ['0', answer], f'C11 result {line}')
            continue
        require((name, arg) == ('Escape', '0') and cols[3:6] == ['12', '-', '9'] and
                cols[10:13] == ['3', '1', '1'] and cols[14] == 'Cells.dll',
                f'wrong exception state {line}')
        origin = tuple(map(int, (cols[6], cols[7], cols[9])))
        require(min(origin) > 0, 'missing fault position')
    require(origin is not None, 'no escape')
    return origin

def verify_private(folder, name, expected, rows, origin):
    require(expected == rows, f'typed behavior mismatch in {name}')
    log = (folder / (name + '.err')).read_text(encoding='utf-8').splitlines()
    seen = [line.split(',') for line in log if line.startswith('origin,')]
    require(len(seen) == 1 and tuple(map(int, seen[0][1:])) == origin, 'typed/C11 origin mismatch')
    stats = [line.split(',') for line in log if line.startswith('run,')]
    require(len(stats) == 15 and len(log) == 16, 'incomplete typed trace')
    counts = [int(row[3]) for row in stats if row[2] == '0']
    require(len(counts) == 5 and min(counts) > 1, 'missing null-address trace')
    return dict(name=name, rows=len(rows), collections=sum(int(row[7]) for row in stats),
                prefixes=sum(counts) - len(counts) if name.startswith('forward') else 0,
                exact=len(counts) if name.startswith('forward') else 0)


def returned_source():
    """Vary only the address producer. Keep both pinned default-field DLLs intact."""
    text = (HERE / 'Cells.cs').read_text(encoding='utf-8')
    for kind, slots, count in (('Number', 'numbers', 3), ('Item', 'objects', 2)):
        block = (f'        {kind} slot = default;\n        if (path != 0)\n'
                 f'            slot = new {kind}(ref {slots}[0]);\n')
        require(text.count(block) == count, 'changed address producer')
        text = text.replace(block, f'        ref var location = ref Select({slots}, path);\n')
    require(text.count('ref slot.Value') == 5, 'changed address uses')
    text = text.replace('ref slot.Value', 'ref location')
    return text.replace('    private static int[] numbers;', '''    private static ref T Select<T>(T[] slots, int path)
    {
        if (path == 0) return ref System.Runtime.CompilerServices.Unsafe.NullRef<T>();
        return ref slots[0];
    }

    private static int[] numbers;''')


def check_variant(work, opt, dn, ref, fx, csc, returned):
    mode = 'optimized' if opt == '+' else 'unoptimized'
    folder = work / ('returned-' + mode if returned else mode)
    folder.mkdir()
    if returned:
        (folder / 'Cells.cs').write_text(returned_source(), encoding='utf-8', newline='\n')
    else:
        shutil.copyfile(HERE / 'Cells.cs', folder / 'Cells.cs')
    compile_cs = [dn, csc, '-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-deterministic+',
                  '-warnaserror+', '-r:' + str(ref / 'System.Runtime.dll'), '-optimize' + opt]
    run(folder, 'cases', compile_cs + ['-target:library', '-out:Cells.dll', 'Cells.cs'])
    require(sha(folder / 'Cells.dll') == (RETURNED if returned else PINNED)[opt], 'unexpected user DLL')
    run(folder, 'oracle', compile_cs + ['-target:exe', '-out:Oracle.dll', '-r:Cells.dll',
                                       '-r:' + str(ref / 'System.Console.dll'), HERE / 'Oracle.cs'])
    save(folder / 'Oracle.runtimeconfig.json', {'runtimeOptions': {
        'tfm': 'net10.0', 'framework': {'name': 'Microsoft.NETCore.App', 'version': '10.0.14'},
        'rollForward': 'Disable'}})
    expected = run(folder, 'reference', [dn, 'Oracle.dll'])
    reference = hashlib.sha256(('\n'.join(expected) + '\n').encode()).hexdigest()
    require(len(expected) == 150 and reference == 'fc41b3dea552adcfe867fcaa49734ccd19b38f20ca4f5c456258300f00cacab4',
            'unexpected Microsoft result')
    requests = ''.join('NullableLocation.Cases ' + ' '.join(s.split(',')[:2]) + '\n' for s in expected)
    data = requests.encode('ascii')
    (folder / 'requests.txt').write_bytes(data)
    actual = run(folder, 'public', [work / 'host.exe', 'Cells.dll', *(fx / f for f in FRAMEWORK)], data)
    origin = verify_public(expected, actual)
    runs = []
    for order in ('forward', 'reverse'):
        for mode in ('plain', 'stress'):
            name = order + '-' + mode
            rows = run(folder, name, [work / 'observe.exe', 'Cells.dll', fx, order, mode])
            runs.append(verify_private(folder, name, expected, rows, origin))
    return dict(producer='return' if returned else 'field', optimization=opt, dll=sha(folder / 'Cells.dll'),
                oracle=sha(folder / 'Oracle.dll'),
                public=len(actual), origin=origin, internal=runs)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--prefix', required=True, type=Path)
    parser.add_argument('--configuration', required=True, choices=('Debug', 'Release'))
    parser.add_argument('--dotnet', default='dotnet')
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    cl = Path(shutil.which('cl.exe')).resolve(strict=True)
    dn = Path(shutil.which(args.dotnet)).resolve(strict=True)
    ref = dn.parent / 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
    fx = dn.parent / 'shared/Microsoft.NETCore.App/10.0.14'
    csc = dn.parent / 'sdk/10.0.403/Roslyn/bincore/csc.dll'
    source = HERE.parents[2] / 'src'
    prefix = args.prefix.resolve(strict=True)
    library = prefix / 'lib/novaclr.lib'
    header = prefix / 'include/novaclr/api.h'
    host = HERE.parent / 'coverage/csharp/host.c'
    work = args.out.resolve()
    work.mkdir(parents=True)
    inputs = [Path(__file__), HERE / 'Cells.cs', HERE / 'Oracle.cs', HERE / 'observe.cpp',
              host, header, library, dn, cl, csc,
              source / 'vm/object_ops.cpp', source / 'vm/managed_values.h', source / 'prepare/null_borrows.cpp',
              source / 'bcl/net10/restricted_site.cpp',
              ref / 'System.Runtime.dll', ref / 'System.Console.dll', *(fx / f for f in FRAMEWORK)]
    before = {str(file): sha(file) for file in inputs}
    save(work / 'inputs.json', before)
    flags = [cl, '/nologo', '/W4', '/WX', '/utf-8']
    flags += ['/MD', '/O2'] if args.configuration == 'Release' else ['/MDd', '/Od', '/D_ITERATOR_DEBUG_LEVEL=0']
    link = [library, 'bcrypt.lib']
    run(work, 'client', flags + ['/std:c11', '/DFRAMEWORK', '/I' + str(header.parent.parent), host] + link)
    run(work, 'driver', flags + ['/std:c++17', '/EHsc', '/I' + str(source), HERE / 'observe.cpp'] + link)
    results = [check_variant(work, opt, dn, ref, fx, csc, returned)
               for returned in (False, True) for opt in ('+', '-')]
    require(all(sha(path) == before[str(path)] for path in inputs), 'input changed')
    save(work / 'results.json', dict(configuration=args.configuration, client=sha(work / 'host.exe'),
                                     observer=sha(work / 'observe.exe'), cases=results))
    print(args.configuration, '600 C11 calls, 2400 internal calls, both producers, IL variants and load orders OK')


if __name__ == '__main__':
    main()
