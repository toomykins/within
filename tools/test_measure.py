"""Small input fixtures for the release report checks."""
import csv
from collections import Counter, defaultdict
from pathlib import Path
from statistics import median
from tempfile import TemporaryDirectory
import unittest

from measure import ROOT, WORKLOAD, NAMES, RESULTS, STATUS, compare, compare_previous, parse, table, verify_answer

TRACE = """naptime  DM 516.1684  DD 516.1684  UNIX
CHECK lists/a tests/lists.dm:50 PASS
PASS lists/a
CHECK lists/b tests/lists.dm:60 FAIL
XFAIL lists/b
SKIP lists/c  version
1 passed  0 failed  0 errors  1 known  0 unexpected passes  1 skipped  0 unsupported  0 unavailable
2 checks  1 mismatches  0 exceptions
RESULT NEUTRAL
DONE
"""


class Measurements(unittest.TestCase):
    def test_equal_totals_can_hide_a_lost_pass(self):
        swapped = TRACE.replace('lists/a', 'temp').replace('lists/b', 'lists/a').replace('temp', 'lists/b')
        self.assertEqual(compare(parse(TRACE), parse(swapped)), {'lists/a'})

    def test_changed_check_location(self):
        moved = TRACE.replace('dm:50', 'dm:51')
        self.assertEqual(compare(parse(TRACE), parse(moved)), {'lists/a'})

    def test_reject_incomplete_runs(self):
        for log in (TRACE[:-6], TRACE.replace('PASS lists/a', ''), TRACE.replace('2 checks', '3 checks'),
                    TRACE.replace('PASS lists/a', 'PASS lists/a\nPASS lists/a')):
            with self.assertRaises(ValueError):
                parse(log)
        with self.assertRaises(ValueError):
            parse(TRACE, seed=42)

    def test_stock_must_complete(self):
        with self.assertRaises(ValueError):
            compare(parse(TRACE.replace('NEUTRAL', 'ERROR')), parse(TRACE))

    def test_previous_release(self):
        with TemporaryDirectory() as d:
            old, new = Path(d) / 'old', Path(d) / 'new'
            sample = 'order\tcase\tStock\tWithin\n42\tlists/b\tXFAIL\tXPASS\n'
            old.write_text(sample)
            new.write_text(sample.replace('XPASS', 'FAIL'))
            self.assertEqual(compare_previous(old, new), {'lists/b'})
            new.write_text(sample.replace('XFAIL', 'PASS'))
            with self.assertRaises(ValueError):
                compare_previous(old, new)

    def test_measurements_require_correct_results(self):
        verify_answer('[world.log] RESULT=300000\n', 'calls', 'trial')
        for output in ('', 'RESULT=30000', 'RESULT=300000\nRESULT=300000', 'runtime error\nRESULT=300000'):
            with self.assertRaises(ValueError):
                verify_answer(output, 'calls', 'trial')


class Reports(unittest.TestCase):
    def test_published_results(self):
        folders = list((ROOT / 'docs/results').glob('*/summary.md'))
        self.assertTrue(folders)
        guide = (ROOT / 'docs/RELEASES.md').read_text()
        for path in folders:
            with self.subTest(report=path.parent.name):
                link = f'results/{path.parent.name}/summary.md'
                rows = [line for line in guide.splitlines() if line.startswith('|') and link in line]
                self.assertEqual(len(rows), 1)
                cells = [cell.strip() for cell in rows[0].strip('|').split('|')]
                counts = self.check_cases(path.parent)
                self.assertEqual(cells[3:7], [str(counts[k]) for k in ('FAIL', 'ERROR', 'XFAIL', 'XPASS')])
                self.check_medians(path.parent / 'cpu.txt', path.read_text())
                for trials in path.parent.glob('cpu-*.txt'):
                    self.check_medians(trials, path.read_text())

    def check_cases(self, folder):
        counts = Counter()
        with (folder / 'cases.txt').open() as f:
            rows = csv.DictReader(f, delimiter='\t')
            orders = defaultdict(set)
            for row in rows:
                if row['order'] == 'original':
                    counts[row['Within']] += 1
                cases = orders[row['order']]
                self.assertNotIn(row['case'], cases)
                cases.add(row['case'])
                for engine in rows.fieldnames[2:]:
                    self.assertIn(row[engine], STATUS)
            self.assertTrue(orders['original'])
            self.assertEqual(orders['42'], orders['original'])
        return counts

    def check_medians(self, trials, report):
        data = {}
        with trials.open() as f:
            for record in csv.DictReader(f, delimiter='\t'):
                name = record['case']
                self.assertEqual(record['output'], RESULTS[name])
                group = data.setdefault(name, {}).setdefault(record['engine'], {})
                trial = int(record['round'])
                self.assertNotIn(trial, group)
                group[trial] = float(record['cpu_ms'])
        self.assertTrue(data)
        engines = list(next(iter(data.values())))
        self.assertIn('Stock', engines)
        self.assertIn('Within', engines)
        header = ['Workload'] + [NAMES.get(e, e) for e in engines]
        rows = []
        for name, groups in data.items():
            self.assertEqual(list(groups), engines)
            row = [WORKLOAD[name]]
            for samples in groups.values():
                self.assertGreaterEqual(len(samples), 6)
                self.assertEqual(set(samples), set(range(len(samples))))
                row.append(f'{median(t for i, t in samples.items() if i):.3f}')
            rows.append(row)
        self.assertIn(table(header, rows), report)


if __name__ == '__main__':
    unittest.main()
