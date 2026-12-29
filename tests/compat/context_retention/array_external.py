"""Exercise real ExportedType forwarders on the reference runtime and NovaCLR."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = '10.0.14'


def run(work, name, *args, expect=0):
    process = subprocess.run(args, cwd=work, capture_output=True, timeout=180, encoding='utf-8', errors='replace')
    (work / (name + '.out')).write_text(process.stdout, encoding='utf-8')
    (work / (name + '.err')).write_text(process.stderr, encoding='utf-8')
    if process.returncode != expect:
        raise RuntimeError(f'{name} failed {process.returncode}\n{process.stdout}\n{process.stderr}')
    return process.stdout.splitlines()


def prepare(work, root, sources):
    csc = root / 'sdk/10.0.403/Roslyn/bincore/csc.dll'
    ref = root / 'packs/Microsoft.NETCore.App.Ref' / FX / 'ref/net10.0'
    work.mkdir(parents=True, exist_ok=True)

    def compile(name, source, refs=(), binary=False, options=()):
        target = work / (name + '.dll')
        target.parent.mkdir(parents=True, exist_ok=True)
        command = ['dotnet', csc, '/nologo', '/noconfig', '/nostdlib+', '/langversion:14', '/optimize+',
                   '/nullable:enable', '/deterministic+', '/warnaserror+', '/target:exe' if binary else '/target:library',
                   f'/out:{target}', *(f'/r:{path}' for path in sorted(ref.glob('*.dll'))),
                   *(f'/r:{path}' for path in refs), *options, sources / (source + '.cs')]
        run(work, name, *command)
        print(name, hashlib.sha256(target.read_bytes()).hexdigest(), flush=True)
        return target

    # Compile against the original definition then run against the same-named
    # forwarding facade. Referencing the facade at compile time would silently
    # emit TypeRefs directly to Owner and never exercise forwarding.
    stub = compile('contract/Bridge', 'Owner')
    redirect = compile('Redirect', 'Client', [stub])
    owner = compile('Owner', 'Owner')
    bridge = compile('Bridge', 'Bridge', [owner])
    direct = compile('Direct', 'Client', [owner], options=['/define:DIRECT'])
    entry = compile('Reference', 'Reference', [owner, direct, redirect], True)
    config = {'runtimeOptions': {'tfm': 'net10.0', 'framework': {'name': 'Microsoft.NETCore.App', 'version': FX}}}
    entry.with_suffix('.runtimeconfig.json').write_text(json.dumps(config), encoding='utf-8')
    lines = run(work, 'reference', 'dotnet', '--fx-version', FX, entry)
    print('Microsoft .NET', *lines, flush=True)
    if lines != [FX, 'True', 'True'] + ['7', '15', '15', '15', '15'] * 2:
        raise ValueError(f'unexpected Microsoft reference {lines}')
    embedded = [f'/resource:{path},{path.name}' for path in [owner, bridge, redirect]]
    loader = compile('Loader', 'Loader', binary=True, options=embedded)
    loader.with_suffix('.runtimeconfig.json').write_text(json.dumps(config), encoding='utf-8')
    observed = run(work, 'private', 'dotnet', '--fx-version', FX, loader)
    print('Microsoft .NET private loads', *observed, flush=True)
    if observed != [FX, '15', '15']:
        raise ValueError(f'unexpected private results {observed}')
    alias = compile('Alias', 'Alias', binary=True, options=[f'/r:Old={stub}', f'/r:New={owner}'])
    alias.with_suffix('.runtimeconfig.json').write_text(json.dumps(config), encoding='utf-8')
    observed = run(work, 'aliases', 'dotnet', '--fx-version', FX, alias)
    print('Microsoft .NET aliases', *observed, flush=True)
    if observed != [FX, '15', '15']:
        raise ValueError(f'unexpected alias results {observed}')
    return [redirect, direct, bridge, owner], loader, alias


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dotnet-root', type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--sources', type=Path, default=HERE / 'array_external')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--native', type=Path)
    mode.add_argument('--reference-only', action='store_true')
    args = parser.parse_args()
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix='novaclr-forwarded-arrays-'))
    print('Test inputs', work, flush=True)
    root = args.dotnet_root.resolve(strict=True) if args.dotnet_root else Path(shutil.which('dotnet')).resolve().parent
    modules, loader, alias = prepare(work, root, args.sources.resolve(strict=True))
    if args.native:
        fx = root / 'shared/Microsoft.NETCore.App' / FX
        lines = run(work, 'native', args.native.resolve(strict=True), *modules, fx / 'System.Runtime.dll',
                    fx / 'System.Private.CoreLib.dll', loader, alias)
        if lines[-1:] != ['Verified forwarded array identity across calls, registrations and generations']:
            raise RuntimeError(f'missing completion {lines}')
        print(*lines, sep='\n')
    if not args.output:
        shutil.rmtree(work)
