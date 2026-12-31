#!/usr/bin/env python3
"""Report where a profile taken with -profile FILE spent its CPU: by class, DM instruction, DM procedure, native function."""
import argparse
from collections import Counter, defaultdict
import os
import re
import struct
import subprocess

MAGIC = b'WITHINPROFILE 1\n'
SAMPLE = struct.Struct('<dQQIIHHHH24Q')
NO_PROC = 0xfffffffe
RUN = 'Interp::runLoop'
HELPER = re.compile(r'\[|Value::|std::|void std|detail::|operator |__|swap$|String::|Heap::(in|de)cref')
INLINE = re.compile(r'(Frame::(push|pop|popStale|top|slots)|Value::|std::|detail::|constant|truthy|swap|boolv|keep$|modNumbers)')

# What the first native frames above the interpreter's loop belong to. The first pattern found decides.
CLASSES = [(name, re.compile(pattern)) for name, pattern in (
    ('del sweep', r'collectRefs|sweep|clearRefs|tableWalk|visitRoots'),
    ('release to zero', r'dispatchZero|onZero|datumZero|datumDestroying|destroyDatum|freeList|StringTable::destroy|Heap::drain'),
    ('calls: frames and arguments', r'newFrame|freeFrame|unwindFrame|dropEnums|Interp::(clear|drop|enter)|dropExtras|dropStorage|callProc|popArgs|frameGone'),
    ('calls: lookup', r'findProc|memberProc|findVerb|bindNamed|registerCannotOwn|findCallable|globalProcName'),
    ('variables: field read', r'siteField|siteValue|computedVar|getField|slotOf|staticCell|initialOf|coordsOf'),
    ('variables: field write', r'siteStore|siteWritable|setField|storeVisual'),
    ('variables: other', r'loadRef|loadRare|storeRef|readPlace|writePlace|receiverOf|registerFrom|heldReceiver'),
)]
MEMBER_CALL = re.compile(r'opMemberCall|callMember$|opCall$')
LOOP, OPERATOR, BUILTIN, MEMBER, OUTSIDE = 'loop: dispatch and inline operations', \
    'operators: arithmetic, comparison, logic, branches', 'builtins', 'calls: member dispatch, builtin methods', \
    'outside DM: sending, network, scheduler'

# The instructions a compiler could turn into machine code where their operands are numbers.
OPERATORS = frozenset('''
    ADD SUB MUL DIV MOD POW MODFLOAT NEG BAND BOR BXOR BNOT SHL SHR
    ADDA SUBA MULA DIVA MODA MODFLOATA ANDA ORA XORA SHLA SHRA ASSIGNINTO ASSIGNRESULT
    INC DEC PREINC PREDEC POSTINC POSTDEC
    EQ.a EQ.b EQ.m NE LT GT LE GE EQUIV NEQUIV COMPARE NOT AND OR ISNULL ISNUM ISTEXT
    ABS MIN MAX CLAMP SIGN ROUND1 ROUND2 CEIL TRUNC FRACT SQRT SQUARE RECIPROCAL
    FORSETUP FORRANGE FORSTEPSETUP FORSTEP SWITCH VSWITCH JMP JMPLOOP JZ JT JF JTL JFL
    PUSHI16 PUSHK POPN DUP NULLCOND NULLCONDASSIGN REG_SAVE REG_RESTORE INDEX_SAVE INDEX_RESTORE
'''.split())
# What they do for lists, looks, icons, text and the like instead. arith() asks for each of those kinds before it adds two
# numbers; the asking stays with the operators.
ENGINE = re.compile(r'\bList::|listCompound|listBinary|copyList|makeList|(append|remove|combine)Operator|[oO]verlay|'
                    r'lookOf|sameVars|Appearance|(^| )icon::(?!hotList|Cell::packExcess)|eachCell|(vector|matrix|pixloc)[A-Z]|StringTable|Heap::|'
                    r'Interp::str|toText|callFromNative|contentsAdd|Datum::find')


def classify(frames, op=''):
    """The class of a native stack, innermost function first, in the instruction `op`."""
    if RUN not in frames:
        return OUTSIDE
    above = frames[:frames.index(RUN)]
    if all(INLINE.match(f) for f in above):
        return LOOP
    joined = ' '.join(above)
    for name, pattern in CLASSES:
        if pattern.search(joined):
            return name
    if MEMBER_CALL.search(above[-1]):
        return MEMBER
    return OPERATOR if op in OPERATORS and not ENGINE.search(joined) else BUILTIN


def parse(raw):
    """The samples of a profile, the proc names of each world, the opcode names and the memory map."""
    if not raw.startswith(MAGIC):
        raise ValueError('no profile of within')
    samples, worlds, ops, maps, at = [], [], {}, '', len(MAGIC)
    while at + 8 <= len(raw):
        kind, size = struct.unpack_from('<II', raw, at)
        body, at = raw[at + 8:at + 8 + size], at + 8 + size
        if len(body) < size:  # the server was killed while it wrote
            body = body[:len(body) // SAMPLE.size * SAMPLE.size] if kind == ord('S') else b''
        if kind == ord('S'):
            samples += SAMPLE.iter_unpack(body)
        elif kind == ord('N'):
            worlds.append(body.decode(errors='replace').split('\n')[:-1])
        elif kind == ord('O'):
            ops = {int(k): v for k, v in (l.split(' ', 1) for l in body.decode().splitlines())}
        elif kind == ord('M') and body:
            maps = body.decode(errors='replace')
    return samples, worlds, ops, maps


def proc_name(sample, worlds):
    gid, world = sample[3], sample[8]
    if gid == NO_PROC:
        return '(outside any procedure)'
    names = worlds[world - 1] if 0 < world <= len(worlds) else []
    if gid < len(names):
        return names[gid]
    return '(variable initialisers)' if gid == 0xffffffff else '(renamed verbs)'


def short(name):
    return re.sub(r'\(.*', '', re.sub(r'within::|vm::|game::|\(anonymous namespace\)::', '', name))


class Symbols:
    """Function names, inlined ones included, for the addresses of one binary; other modules give their file name."""

    def __init__(self, samples, maps, binary):
        self.modules, base = [], None
        for line in maps.splitlines():
            m = line.split(None, 5)
            if len(m) < 6:
                continue
            lo, hi = (int(x, 16) for x in m[0].split('-'))
            name = os.path.basename(m[5].replace(' (deleted)', ''))
            if name == os.path.basename(binary):
                base = lo if base is None else min(base, lo)
            if 'x' in m[1]:
                self.modules.append((lo, hi, name))
        if base is None:
            raise ValueError(f'the profile is not of a program called {os.path.basename(binary)}')
        self.names, self.of = {}, {}
        own = set()
        for s in samples:
            for k, pc in enumerate(s[9:]):
                if not pc:
                    break
                pc -= k > 0  # the call, not where it returns to
                if self.module(pc) == os.path.basename(binary):
                    own.add(pc)
        out = subprocess.run(['addr2line', '-e', binary, '-i', '-f', '-C', '-a'], text=True, check=True, capture_output=True,
                             input='\n'.join(hex(pc - base) for pc in own)).stdout.splitlines()
        lines = iter(out)
        for line in lines:
            if line.startswith('0x'):
                names = self.names.setdefault(int(line, 16) + base, [])
            else:
                names.append(short(line))
                next(lines)

    def module(self, pc):
        if pc not in self.of:
            self.of[pc] = next((name for lo, hi, name in self.modules if lo <= pc < hi), '?')
        return self.of[pc]

    def frames(self, sample):
        out = []
        for k, pc in enumerate(sample[9:]):
            if not pc:
                break
            pc -= k > 0
            out += self.names.get(pc) or [f'[{self.module(pc)}]']
        return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('profile')
    p.add_argument('binary', help='the program that wrote it, unchanged')
    p.add_argument('--from', dest='since', type=float, help='first second of the window, since 1970')
    p.add_argument('--to', type=float, help='last second of the window, since 1970')
    p.add_argument('--op', help='only samples in this instruction, such as PUSHVAR')
    p.add_argument('--proc', help='only samples in this procedure; its instructions are listed by index')
    p.add_argument('--class', dest='only', help='only samples of this class')
    p.add_argument('--top', type=int, default=30)
    a = p.parse_args()
    with open(a.profile, 'rb') as f:
        samples, worlds, ops, maps = parse(f.read())
    if a.since is not None:
        samples = [s for s in samples if s[0] >= a.since]
    if a.to is not None:
        samples = [s for s in samples if s[0] < a.to]
    if not samples:
        raise SystemExit('no samples')
    total = sum(s[7] for s in samples)
    cpu = (samples[-1][1] - samples[0][1]) / 1e6
    print(f'{len(samples)} samples for {total} ms; the thread computed {cpu:.0f} ms in {samples[-1][0] - samples[0][0]:.1f} s')
    symbols = Symbols(samples, maps, a.binary)
    tables = {k: Counter() for k in ('class', 'instruction', 'procedure', 'function', 'function and what it calls')}
    where, by_op, shown, operands = Counter(), defaultdict(Counter), 0, 0
    for s in samples:
        inside, weight = s[3] != NO_PROC, s[7]
        op = ops.get(s[5], hex(s[5])) if inside else '(none)'
        proc = proc_name(s, worlds)
        frames = symbols.frames(s)
        kind = classify(frames, op)
        if (a.op and op != a.op) or (a.proc and proc != a.proc) or (a.only and kind != a.only):
            continue
        shown += weight
        operands += weight if op in OPERATORS and kind.startswith('variables') else 0
        tables['class'][kind] += weight
        tables['instruction'][op] += weight
        tables['procedure'][proc] += weight
        tables['function'][next((f for f in frames if not HELPER.match(f)), frames[0])] += weight
        for f in set(frames):
            tables['function and what it calls'][f] += weight
        by_op[op][kind] += weight
        where[f'{s[4]:5} {op}'] += weight
    if a.op or a.proc or a.only:
        print(f'{shown} ms of them ({100 * shown / total:.2f}%) match')
    for name, table in tables.items():
        rows = table.most_common(None if name == 'class' else a.top)
        rest = sum(table.values()) - sum(n for _, n in rows)
        print(f'\n## By {name}')
        for key, n in rows:
            print(f'{100 * n / total:7.2f}%  {key}')
        if rest and name != 'function and what it calls':
            print(f'{100 * rest / total:7.2f}%  ({len(table) - len(rows)} more)')
        if name == 'class':
            most = table[LOOP] + table[OPERATOR]
            print(f'the most that compiling plain operations saves: loop and operators {100 * most / total:.2f}%, '
                  f'with the variables the operators read and write {100 * (most + operands) / total:.2f}%')
    print('\n## The classes of each instruction')
    for op, n in tables['instruction'].most_common(min(a.top, 14)):
        print(f'{op:16}', ', '.join(f'{k} {100 * v / total:.1f}' for k, v in by_op[op].most_common(5)))
    if a.proc:
        print('\n## Its instructions')
        for key, n in where.most_common(a.top):
            print(f'{100 * n / total:7.2f}%  {key}')


if __name__ == '__main__':
    main()
