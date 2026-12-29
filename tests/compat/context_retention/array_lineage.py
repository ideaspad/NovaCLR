"""Check ordinary reference-array inheritance through local and forwarded TypeRefs."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = '10.0.14'
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def run(work, label, *cmd, expect=0):
    cp = subprocess.run(cmd, cwd=work, encoding='utf-8', errors='replace', capture_output=True, timeout=180)
    (work / (label + '.out')).write_text(cp.stdout, encoding='utf-8')
    (work / (label + '.err')).write_text(cp.stderr, encoding='utf-8')
    if cp.returncode != expect:
        raise RuntimeError(f'{label} exited {cp.returncode}\n{cp.stdout}\n{cp.stderr}')
    return cp.stdout.splitlines()


def prepare(work, root, source):
    work.mkdir(exist_ok=True, parents=True)
    refs = root / 'packs/Microsoft.NETCore.App.Ref' / FX / 'ref/net10.0'
    csc = root / 'sdk/10.0.403/Roslyn/bincore/csc.dll'

    def compile(name, symbols, dependencies=(), binary=False):
        target = work / (name + '.dll')
        target.parent.mkdir(exist_ok=True, parents=True)
        run(work, name, 'dotnet', csc, '/nologo', '/noconfig', '/nostdlib+', '/langversion:14',
            '/optimize+', '/deterministic+', '/warnaserror+', '/target:exe' if binary else '/target:library',
            '/define:' + symbols, f'/out:{target}', *(f'/r:{path}' for path in sorted(refs.glob('*.dll'))),
            *(f'/r:{path}' for path in dependencies), source)
        print(name, hashlib.sha256(target.read_bytes()).hexdigest(), flush=True)
        return target

    # Build the caller against the old contract, never against the facade.
    stub = compile('contract/FamilyBridge', 'DEFINITIONS')
    indirect = compile('FamilyForwarded', 'CALLER', [stub])
    owner = compile('FamilyOwner', 'DEFINITIONS;CALLER;LOCAL')
    direct = compile('FamilyDirect', 'CALLER;ORIGINAL', [owner])
    compile('FamilyBridge', 'BRIDGE', [owner])
    twin = compile('FamilyTwin', 'DEFINITIONS')
    aliases = compile('FamilyAliases', 'ALIASES', [f'Old={stub}', f'Current={owner}', f'Twin={twin}'])
    entry = compile('FamilyReference', 'REFERENCE', [owner, direct, indirect, aliases], True)
    config = {'runtimeOptions': {'tfm': 'net10.0', 'framework': {'name': 'Microsoft.NETCore.App', 'version': FX}}}
    entry.with_suffix('.runtimeconfig.json').write_text(json.dumps(config), encoding='utf-8')
    rows = run(work, 'reference', 'dotnet', '--fx-version', FX, entry)
    print('Microsoft .NET', *rows, flush=True)
    if rows != [FX] + ['15'] * 15 + ['0', '15', '1']:
        raise ValueError(f'unexpected reference result {rows}')
    compile('initialized/FamilyOwner', 'DEFINITIONS;MODULE_INIT')


def verify(work, root, native):
    fx = root / 'shared/Microsoft.NETCore.App' / FX
    runtime = ['--load', fx / 'System.Runtime.dll', '--load', fx / 'System.Private.CoreLib.dll']
    for kind in ('Owner', 'Direct', 'Forwarded', 'Aliases'):
        refs = []
        calls = []
        if kind == 'Owner':
            calls.append(('Family.Owner', 'Lazy', 15))
        else:
            if kind in ('Forwarded', 'Aliases'):
                refs.extend(['--load', work / 'FamilyBridge.dll'])
            refs.extend(['--load', work / 'FamilyOwner.dll'])
            if kind == 'Aliases':
                refs.extend(['--load', work / 'FamilyTwin.dll'])
        caller = 'Samples.' + ('Local' if kind == 'Owner' else kind)
        methods = ('Shared', 'Separate') if kind == 'Aliases' else ('Warm', 'Repeat', 'Covariance', 'Reject', 'Narrow')
        for method in methods:
            calls.append((caller, method, 0 if method == 'Warm' else 15))
        if kind == 'Owner':
            calls.append(('Family.Owner', 'Allocation', 15))
        rows = work / (kind + '.tsv')
        rows.write_text(''.join('\t'.join([owner, method, *(str(x ^ mask) for x in INPUTS)]) + '\n'
                                for owner, method, mask in calls), encoding='utf-8', newline='\n')
        result = run(work, native.stem + '-' + kind, native, *runtime, *refs, work / ('Family' + kind + '.dll'), rows)
        expected = [f'PASS {owner}::{method} 5' for owner, method, _ in calls]
        expected.append(f'NovaCLR priority methods={len(calls)} rows={5 * len(calls)} exceptions=0')
        if result != expected:
            raise ValueError(f'incomplete verification {result}')
        print(*result, sep='\n', flush=True)

    # Do not import a foreign module with a module initializer into the
    # passive array identity path, including through an ExportedType.
    for kind in ('Direct', 'Forwarded'):
        caller = 'Samples.' + kind
        rows = work / ('guard-' + kind + '.tsv')
        rows.write_text('\t'.join([caller, 'Warm', *map(str, INPUTS)]) + '\n', encoding='utf-8')
        refs = ['--load', work / 'FamilyBridge.dll'] if kind == 'Forwarded' else []
        label = native.stem + '-guard-' + kind
        result = run(work, label, native, *runtime, *refs, '--load', work / 'initialized/FamilyOwner.dll',
                     work / ('Family' + kind + '.dll'), rows, expect=1)
        errors = (work / (label + '.err')).read_text(encoding='utf-8').splitlines()
        statuses = [row for row in errors if ' status=' in row]
        expected = [f'{caller}::Warm input={x} expected={x} actual={2**31-1 if x == -(2**31) else -(2**31)} status=5'
                    for x in INPUTS]
        if statuses != expected or result != ['NovaCLR priority methods=1 rows=5 exceptions=0']:
            raise ValueError(f'unexpected module initializer behavior {result} {errors}')
        print(f'Preserved module initializer guard for {kind} on all five inputs', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dotnet-root', type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--source', type=Path, default=HERE / 'ArrayLineage.cs')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--plain', type=Path)
    mode.add_argument('--reference-only', action='store_true')
    args = parser.parse_args()
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix='novaclr-array-lineage-'))
    print('Test inputs', work, flush=True)
    root = args.dotnet_root.resolve(strict=True) if args.dotnet_root else Path(shutil.which('dotnet')).resolve().parent
    prepare(work, root, args.source.resolve(strict=True))
    if args.plain:
        verify(work, root, args.plain.resolve(strict=True))
    if not args.output:
        shutil.rmtree(work)
