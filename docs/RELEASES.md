# Release measurements

The table compares Within on the same [naptime server suite](https://github.com/auxtools/naptime/tree/53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679). Each row uses the original test order and the indicated DreamMaker and DreamDaemon build. Each report includes the shuffled run, CPU timings and test conditions.

| Build | Reference | Stock passes retained | FAIL | ERROR | XFAIL | XPASS | Report |
|---|---|---:|---:|---:|---:|---:|---|
| [0.1.0](https://github.com/toomykins/within/releases/tag/v0.1.0) · experimental | 516.1684 | 810 / 810 | 0 | 1 | 154 | 39 | [Results](results/0.1.0/summary.md) |
| [33549a3](https://github.com/toomykins/within/tree/33549a3ab8d0c8d289f616da2a84792bf5f26442) · baseline | 516.1684 | 810 / 810 | 2 | 1 | 152 | 39 | [Results](results/33549a3/summary.md) |

## Reading the numbers

A retained case is one that passes on DreamDaemon and on the other server with the same sequence of check locations and outcomes. Only cases that stock passes enter the denominator. This lets two servers be compared even when one reports a different engine version and the suite classifies known failures differently. Passing a check can still allow multiple valid values.

The remaining columns count cases that naptime classifies as failures (FAIL), errors (ERROR), expected failures (XFAIL) and unexpected passes (XPASS) on Within. These counts cover the full suite. In 0.1.0, two failures became expected failures because the results now match DreamDaemon. The error concerns a case that also fails on DreamDaemon, so it falls outside the 810 passing cases.

Compare rows that use the same reference build and suite revision. An unexpected pass can differ from behavior a game relies on. Each report lists skipped, unsupported and unavailable cases separately.

CPU time is the sum of user and system time of a fresh server process. Each workload includes startup, loading, execution and shutdown. Timing excludes DreamMaker compilation. No startup cost is subtracted. One warm-up is excluded, the engine order rotates, and each server uses the same logical CPU. Wall times include different tick and shutdown delays. The empty world shows the approximate fixed cost.

## Measuring a release

Use the exact Linux x86-64 binary intended for distribution. Run CTest first. Run the measurements on an idle machine with no other benchmarks running. The tool uses Python 3, Git, tar and a local stock installation. It runs the main server suite from [naptime](https://github.com/auxtools/naptime/tree/53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679). The pinned tree is read with `git archive`. The client tests and separate compiler projects are outside the scope of this comparison.

From the repository root, set `STOCK` to the installation directory containing `bin/DreamMaker` and `bin/DreamDaemon`. Select an available CPU and an unused output directory. Set `PREVIOUS` to the preceding report for the same stock build.

```bash
git clone https://github.com/auxtools/naptime.git ../naptime
git -C ../naptime checkout --detach 53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679
cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure --no-tests=error
python3 -B tools/test_measure.py
STOCK=/opt/byond
CPU=6
PREVIOUS=docs/results/33549a3/cases.txt
OUTPUT=../results-$(git rev-parse --short HEAD)
python3 tools/measure.py --within build/within_d --byond "$STOCK" \
  --naptime ../naptime --previous "$PREVIOUS" --cpu "$CPU" --out "$OUTPUT"
```

The servers bind to loopback. Run in an isolated environment with loopback available. The tool starts each compatibility run in a fresh directory, repeats it with seed 42, then runs the CPU workloads sequentially. `--only compatibility` and `--only cpu` select one part. For a different reference build, use a separate output directory and omit `--previous` until a matching baseline exists.

Optional inputs for comparisons with other projects are listed below. Use local builds and record their exact revisions.

| Option | Input |
|---|---|
| `--mixed` | Path to [DMRun’s mixed benchmark](https://github.com/sernseek/dmrun/blob/00cf15172177b00ab597878889410ef3ca3a46df/examples/bench/bench.dme). The tool checks the file hash. |
| `--dmrun` | DMRun executable built with JIT support. Runs the CPU workloads with the JIT enabled and disabled. |
| `--rustdream` | RustDream executable. Runs the compiled worlds and the CPU workloads. |

The tool stops on incomplete logs, failed commands and wrong benchmark output. A completed comparison exits nonzero if Within loses a passing stock case, changes a check sequence in one, or loses a previously satisfied case. The summary still records differences for review. A zero comparison exit does not imply a clean naptime result. Always review the suite's own result and the case file.

## Verifying the package

Run the [guest connection test](../game/tests/join_test.cpp) from the matching source build against the server and example world extracted from the release archive. Set `PACKAGE` to the extracted directory.

```bash
build/game/within_join_test "$PACKAGE/within_d" "$PACKAGE/example/hello.dmb"
```

The test starts the server on loopback, connects a guest, checks the greeting, disconnects and verifies logout and normal shutdown. Record the outcome and the executable hash in the report.

## Game-specific observations

A game can exercise interactions absent from the small test worlds. Keep observations in a separate section of the report. Identify the game revision, map, configuration, client, native extensions, player count, actions and duration. Record runtime messages and any untested steps. Compare runs only when the scenario and environment match.

For timing samples, record the tick budget, number of ticks over budget, peak resident memory and available percentiles. Label per-interval statistics separately from percentiles of the full run. A functional test with a few local clients cannot establish player capacity.

## Release checklist

1. Record the source revision, binary SHA-256, build options, host CPU, OS, compiler and all comparison revisions. Verify that the extracted package contains the measured executable.
2. Run the matching stock version and both test orders. Review every changed case ID, including unexpected passes and skips. Repeat discrepancies using `-params "verbose=1&trace=1&exact=1&filter=CASE"`. Keep a reduced regression world for confirmed fixes.
3. Run at least five measured samples after warm-up. Check the per-run output and ranges. Include each comparison engine that ran successfully. Mark missing measurements and explain changed inputs. Rerun the previous binary on the same host before attributing a change to the new release.
4. Run the package test above. Document any additional game tests with their scope and limitations.
5. Copy the reviewed `summary.md`, `cases.txt` and `cpu.txt` into a new directory under `docs/results/`. Include the environment, limits and findings. Keep raw logs local. Add a row using the original order and primary reference above. Link the report from the release notes. Do not copy previous results forward as new measurements.
