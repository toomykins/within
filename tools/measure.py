#!/usr/bin/env python3
"""Measure a Linux release binary against a matching stock compiler and server."""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import os
from pathlib import Path
import re
import shutil
import signal
import statistics
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
SUITE = '53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679'
MIXED = 'f3dba1cc2ae1cf8a0e05d9fb78032ef5b430fe30b39582e697fb4fada2f5e4b9'
RESULTS = {'empty': 'RESULT=0', 'tight': 'RESULT=899998', 'calls': 'RESULT=300000',
           'lists': 'RESULT=9.99993e+09', 'bench': 'total=2999998 n=1000000 len=10000 s=1000'}
WORKLOAD = {'empty': 'Empty world', 'bench': 'Mixed loop', 'tight': 'Arithmetic',
            'calls': 'Procedure calls', 'lists': 'Lists'}
NAMES = {'Stock': 'DreamDaemon', 'DMRun': 'DMRun JIT', 'DMRunNoJit': 'DMRun JIT off'}
STATUS = 'PASS FAIL ERROR XFAIL XPASS SKIP UNSUPPORTED UNAVAILABLE'.split()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def execute(cmd, directory, log, stock=None, limit=90, jit=True):
    env = os.environ.copy()
    for key in ('LD_LIBRARY_PATH', 'BYOND_SYSTEM', 'DMRUN_JIT'):
        env.pop(key, None)
    if stock:
        env.update(BYOND_SYSTEM=str(stock), LD_LIBRARY_PATH=str(stock / 'bin'))
    if cmd[1] == 'run':
        env['DMRUN_JIT'] = '1' if jit else '0'
    home = directory / 'home'
    home.mkdir(exist_ok=True)
    env['HOME'] = str(home)
    with log.open('wb') as output:
        start = time.monotonic_ns()
        with subprocess.Popen(cmd, cwd=directory, env=env, stdin=subprocess.DEVNULL,
                              stdout=output, stderr=subprocess.STDOUT, start_new_session=True) as child:
            def cancel(*_):
                os.killpg(child.pid, signal.SIGKILL)
            old = signal.signal(signal.SIGALRM, cancel)
            signal.alarm(limit)
            try:
                _, status, usage = os.wait4(child.pid, 0)
                child.returncode = os.waitstatus_to_exitcode(status)
            finally:
                signal.alarm(0)
                signal.signal(signal.SIGALRM, old)
        wall = (time.monotonic_ns() - start) / 1e6
    require(not child.returncode, f'{cmd[0]} exited {child.returncode}, see {log}')
    return 1000 * (usage.ru_utime + usage.ru_stime), wall


def compile_world(args, folder, name):
    log = args.logs / f'{name}.compile'
    execute([args.byond / 'bin/DreamMaker', name + '.dme'], folder, log, args.byond)
    require((folder / (name + '.dmb')).is_file(), f'no compiled world for {name}')


def run_world(args, folder, name, engine, label, params=''):
    log = args.logs / (label + '.log')
    dmb = name + '.dmb'
    if engine == 'Stock':
        cmd = [args.byond / 'bin/DreamDaemon', dmb, '0', '-close', '-invisible', '-safe',
               '-ip', '127.0.0.1', '-params', params]
    elif engine == 'Within':
        cmd = [args.within, dmb, '0', '-ip', '127.0.0.1', '-safe', '-invisible',
               '-no-export-net', '-worldlog-rate', '0', '-params', params]
    elif engine == 'RustDream':
        cmd = [args.rustdream, dmb, '--auto', '--listen', '127.0.0.1:44715', '--params', params]
    else:
        cmd = [args.dmrun, 'run', name + '.dme', '--headless', '--fast',
               '--warm-next-round', 'off', '--ticks', '500']
    cpu, wall = execute(cmd, folder, log, args.byond if engine == 'Stock' else None,
                        jit=engine != 'DMRunNoJit')
    return log.read_text(errors='replace'), cpu, wall


def verify_answer(output, case, label):
    answers = re.findall(r'^(?:\[world\.log\] )?((?:RESULT|total)=.*)$', output, re.M)
    require(answers == [RESULTS[case]], f'{label} unexpected output {answers}')
    require(not re.search('runtime error|infinite loop|exception|watchdog|panic', output, re.I),
            f'{label} reported an error')


def benchmark(args, tmp):
    engines = ['Stock', 'Within']
    if args.rustdream:
        engines.append('RustDream')
    if args.dmrun:
        engines.extend(['DMRun', 'DMRunNoJit'])
    rows = []
    os.sched_setaffinity(0, {args.cpu})
    with (args.out / 'cpu.txt').open('x', newline='') as f:
        writer = csv.writer(f, delimiter='\t', lineterminator='\n')
        writer.writerow(['case', 'engine', 'round', 'cpu_ms', 'elapsed_ms', 'output'])
        for name in ['empty', 'bench', 'tight', 'calls', 'lists']:
            if name == 'bench' and not args.mixed:
                continue
            source = args.mixed if name == 'bench' else ROOT / 'vm/tests/bench' / (name + '.dme')
            if name == 'bench':
                require(digest(source) == MIXED, 'unexpected mixed benchmark revision')
            wd = tmp / name
            wd.mkdir()
            shutil.copyfile(source, wd / (name + '.dme'))
            compile_world(args, wd, name)
            samples = defaultdict(list)
            for i in range(args.rounds + 1):
                offset = i % len(engines)
                for engine in engines[offset:] + engines[:offset]:
                    label = f'{name}-{engine}-{i}'
                    output, cpu, wall = run_world(args, wd, name, engine, label)
                    verify_answer(output, name, label)
                    if i and engine.startswith('DMRun'):
                        require('[cache] hit' in output, f'{label} missing parse cache hit')
                    writer.writerow([name, engine, i, f'{cpu:.3f}', f'{wall:.3f}', RESULTS[name]])
                    f.flush()
                    if i:
                        samples[engine].append(round(cpu, 3))
            row = [WORKLOAD[name]] + [f'{statistics.median(samples[e]):.3f}' for e in engines]
            rows.append(row)
            print(*row, flush=True)
    return ['Workload'] + [NAMES.get(e, e) for e in engines], rows


def parse(output, seed=None):
    """Refuse truncated logs even when the process exited normally."""
    versions = re.findall(r'^naptime  DM (\d+\.\d+)  DD (\d+\.\d+) ', output, re.M)
    require(len(versions) == 1, 'missing or repeated suite header')
    if seed is not None:
        require(f'SEED {seed}' in output.splitlines(), 'requested seed not applied')
    end = re.findall(r'^(\d+ passed .* unavailable)\n(\d+) checks .* exceptions\nRESULT (\w+)\nDONE$', output, re.M)
    require(len(end) == 1, 'missing or repeated suite summary')
    totals, count, result = end[0]
    cases = {}
    checks = defaultdict(list)
    for line in output.splitlines():
        fields = line.split()
        if not fields:
            continue
        if fields[0] == 'CHECK':
            _, case, location, state = fields
            checks[case].append((location, state))
        elif fields[0] in STATUS:
            state, case = fields[:2]
            require(case not in cases, f'duplicate case {case}')
            cases[case] = state
    counts = Counter(cases.values())
    require([counts[k] for k in STATUS] == list(map(int, re.findall(r'\d+', totals))),
            'case counts disagree, check log suppression')
    require(checks.keys() <= cases.keys() and sum(map(len, checks.values())) == int(count),
            'missing check records')
    require(all(checks[k] and all(s == 'PASS' for _, s in checks[k])
                for k, v in cases.items() if v in ('PASS', 'XPASS')), 'incomplete passing case')
    return versions[0], cases, checks, result


def compare(reference, candidate):
    (compiler, stock), expected, a, status = reference
    (other, _), actual, b, _ = candidate
    require(compiler == stock == other, 'expected a matched stock compiler and server')
    require(status in ('NEUTRAL', 'PASS') and 'PASS' in expected.values(), 'invalid stock reference')
    require(expected.keys() == actual.keys(), 'different case IDs')
    return {k for k in expected if expected[k] == 'PASS' and
            (actual[k] not in ('PASS', 'XPASS') or a[k] != b[k])}


def compare_previous(previous, current):
    def read(path):
        with path.open() as f:
            records = list(csv.DictReader(f, delimiter='\t'))
        rows = {(r['order'], r['case']): r for r in records}
        require(rows and len(rows) == len(records), 'empty or duplicate case records')
        return rows

    old, new = read(previous), read(current)
    require(old.keys() == new.keys() and all(old[k]['Stock'] == new[k]['Stock'] for k in old),
            'stock baseline changed, compare matching builds and test revisions')
    passing = ('PASS', 'XPASS')
    return {k[1] for k in old if old[k]['Within'] in passing and new[k]['Within'] not in passing}


def compatibility(args, tmp):
    commit = subprocess.check_output(['git', '-C', args.naptime, 'rev-parse', 'HEAD'], text=True).strip()
    require(commit == SUITE, f'expected naptime {SUITE}')
    base = tmp / 'suite'
    base.mkdir()
    # Read the pinned tree so a local change or stale world cannot affect a run.
    with tempfile.TemporaryFile() as archive:
        subprocess.run(['git', '-C', args.naptime, 'archive', SUITE, 'naptime.dme',
                        'tests', 'compat', 'framework', 'isolated'], check=True, stdout=archive)
        archive.seek(0)
        subprocess.run(['tar', '-xf', '-'], cwd=base, stdin=archive, check=True)
    compile_world(args, base, 'naptime')
    engines = ['Stock', 'Within'] + (['RustDream'] if args.rustdream else [])
    summary = []
    failures = set()
    with (args.out / 'cases.txt').open('x') as out:
        print('order', 'case', *engines, sep='\t', file=out)
        for seed in (None, 42):
            order = 'original' if seed is None else str(seed)
            params = 'verbose=1&trace=1&filter=' if seed is None else f'verbose=1&trace=1&seed={seed}&filter='
            runs = {}
            for engine in engines:
                label = f'naptime-{order}-{engine}'
                wd = shutil.copytree(base, tmp / label)
                raw, _, _ = run_world(args, wd, 'naptime', engine, label, params)
                runs[engine] = parse(raw, seed)
                diff = compare(runs['Stock'], runs[engine])
                if engine == 'Within':
                    failures.update(diff)
                versions, cases, _, outcome = runs[engine]
                ref = runs['Stock'][1]
                total = list(ref.values()).count('PASS')
                extra = sum(ref[k] == 'XFAIL' and cases[k] in ('PASS', 'XPASS') for k in ref)
                counts = Counter(cases.values())
                row = [order, engine, versions[1], f'{total-len(diff)}/{total}', extra,
                       counts['FAIL'], counts['ERROR'], counts['SKIP'], counts['UNSUPPORTED'],
                       counts['UNAVAILABLE'], outcome]
                summary.append(row)
                print(*row, flush=True)
            for name in sorted(runs['Stock'][1]):
                print(order, name, *(runs[e][1][name] for e in engines), sep='\t', file=out)
    if args.previous:
        failures.update(compare_previous(args.previous, args.out / 'cases.txt'))
    header = ['Order', 'Engine', 'Reported build', 'Stock passes retained', 'Other passes',
              'FAIL', 'ERROR', 'Skipped', 'Unsupported', 'Unavailable', 'Result']
    return header, summary, failures


def table(header, rows):
    return '\n'.join('| ' + ' | '.join(map(str, r)) + ' |' for r in [header, ['---'] * len(header), *rows])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('within', 'byond', 'naptime', 'mixed', 'dmrun', 'rustdream', 'out'):
        parser.add_argument('--' + name, type=lambda s: Path(s).resolve(), required=name in ('within', 'byond', 'out'))
    parser.add_argument('--previous', type=Path, help='cases.txt from the preceding release')
    parser.add_argument('--only', choices=['cpu', 'compatibility'])
    parser.add_argument('--rounds', type=int, default=5)
    parser.add_argument('--cpu', type=int)
    args = parser.parse_args()
    compat, speed = args.only != 'cpu', args.only != 'compatibility'
    if args.previous and not compat:
        parser.error('--previous requires compatibility measurements')
    if compat and not args.naptime:
        parser.error('specify --naptime with a pinned checkout')
    if speed and (args.cpu not in os.sched_getaffinity(0) or args.rounds < 1):
        parser.error('specify --cpu with an available logical CPU and at least one measured round')
    args.out.mkdir(parents=True, exist_ok=False)
    args.logs = args.out / 'logs'
    args.logs.mkdir()
    lines = ['# Within measurements', '', f'Server SHA-256 `{digest(args.within)}`', '']
    failures = set()
    with tempfile.TemporaryDirectory() as work:
        if compat:
            header, rows, failures = compatibility(args, Path(work))
            lines += ['## Server compatibility', '', f'naptime revision `{SUITE}`.', '',
                      table(header, rows), '', 'Other passes count cases marked XFAIL by stock. '
                      'The reported build affects known-failure recognition.', '',
                      '[Case results](cases.txt)', '']
        if speed:
            header, rows = benchmark(args, Path(work))
            lines += ['## Process CPU time', '', f'Median milliseconds on logical CPU {args.cpu} '
                      f'over {args.rounds} runs after one warm-up. Lower is better.', '',
                      table(header, rows), '', '[Trials](cpu.txt)', '']
    if failures:
        lines += ['## Cases requiring review', '', *[f'- `{k}`' for k in sorted(failures)]]
    (args.out / 'summary.md').write_text('\n'.join(lines))
    if failures:
        raise SystemExit(f'Within lost passes or changed check sequences on {len(failures)} cases')


if __name__ == '__main__':
    main()
