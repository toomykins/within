# Within 0.1.0

Within retained **810 of 810** cases that DreamDaemon 516.1684 passed in the main naptime server suite. The suite still reported **ERROR** on Within. One case exposed a difference in reference counts after an output operation failed.

## Compatibility

Each pair of servers loaded the same world compiled by the indicated DreamMaker version. A case counts as retained when it passes on both servers with the same sequence of check locations and outcomes. The original order and a shuffled order with seed 42 gave the same totals.

| DreamMaker and DreamDaemon | Stock passes | Retained by Within | Missing |
|---|---:|---:|---:|
| 516.1667 | 763 | 756 | 7 |
| **516.1684** | **810** | **810** | **0** |
| 516.1689 | 838 | 823 | 15 |

Within reports version 516.1684. Other compiler versions enable different cases, and a mismatch between compiler and runtime affects how naptime recognizes known failures. See the [totals by build and order](comparisons.txt).

### Primary reference, 516.1684

Each server ran 12,541 checks across 1,004 cases per run. Both skipped 23 cases and marked three unsupported.

| DreamDaemon | Within | Cases |
|---|---|---:|
| Pass | Pass | 810 |
| Known failure | Expected failure | 154 |
| Known failure | Unexpected pass | 39 |
| Known failure | Error | 1 |

The remaining error is `operators/io/infix_error_release`. After three failed output operations, DreamDaemon retained three extra references to a list. Within retained none.

Two [case results](cases.txt) changed from the [baseline](../33549a3/summary.md). JPEG pixel reads and invalid generator division now match DreamDaemon’s known failures. No passing case regressed.

## Process CPU time

DMRun with JIT used the least CPU time on the mixed loop in both runs. DMRun without JIT also finished that workload with less CPU time than Within. Within used less CPU time than DreamDaemon on all four nonempty workloads in both runs.

Each cell gives the median user plus system CPU time in milliseconds over five fresh processes. Lower is better. The first run of each combination warmed the caches and was excluded. Engine order rotated on logical CPU 6. The measurements include startup, loading, execution and shutdown. They exclude DreamMaker compilation.

### Repeat run

| Workload | DreamDaemon | Within | RustDream | DMRun JIT | DMRun JIT off |
| --- | --- | --- | --- | --- | --- |
| Empty world | 14.529 | 3.213 | 3.768 | 3.428 | 3.274 |
| Mixed loop | 792.195 | 386.091 | 1207.001 | 16.606 | 169.769 |
| Arithmetic | 1442.906 | 708.714 | 1208.992 | 24.628 | 379.819 |
| Procedure calls | 2056.782 | 920.925 | 2494.204 | 14.061 | 395.905 |
| Lists | 996.769 | 385.834 | 1064.441 | 279.536 | 372.096 |

[Individual trials for the repeat run](cpu.txt)

### Initial run

| Workload | DreamDaemon | Within | RustDream | DMRun JIT | DMRun JIT off |
| --- | --- | --- | --- | --- | --- |
| Empty world | 15.469 | 3.476 | 4.581 | 3.526 | 3.324 |
| Mixed loop | 827.104 | 441.956 | 1412.994 | 17.511 | 187.489 |
| Arithmetic | 1463.429 | 676.312 | 1124.726 | 24.658 | 405.629 |
| Procedure calls | 2075.889 | 887.278 | 2448.034 | 14.991 | 407.416 |
| Lists | 993.423 | 392.903 | 1122.660 | 294.808 | 377.587 |

[Individual trials for the initial run](cpu-first.txt)

Both runs used a shared host with variable load. All trials produced the expected output. The list checksum has limited printed precision. These results cannot establish a speed change from the baseline.

DreamDaemon 516.1684, Within and RustDream loaded the same compiled worlds. DMRun used the same source, a warm parse cache and fast headless ticks. Timings include JIT compilation. The [earlier comparison](../33549a3/summary.md#separate-source-comparison-5161689) explains why DMRun’s naptime results require a modified suite.

## Package verification

The packaged executable matched the measured binary byte for byte. All 11 checks in the [guest connection test](../../../game/tests/join_test.cpp) passed against the bundled example, including login, greeting, logout and shutdown.

## Local multiplayer sample

Two local [Fugue 0.6.1](https://github.com/toomykins/fugue/releases/tag/v0.6.1) clients verified movement, chat, shared inventory changes and reconnect on /vg/station `f42ed287`. Over [five minutes](ticks.txt), 15 of 3,330 ticks exceeded 90 ms. Mean tick time was 6.54 ms. The server recorded six game faults and zero VM defects during the run. This sample cannot establish player capacity.

## Build and inputs

* [Server source 447abf5](https://github.com/toomykins/within/tree/447abf52f623f5bfb1bf4e717d06b365240a7db4). The server code is unchanged in the release tag.
* AMD Ryzen 9 7900X, Ubuntu 24.04.4 x86-64, GCC 13.3, CMake Release with system SQLite and libjpeg.
* Executable SHA-256 `e009b39185ce4a1b6c7da588886fca660c7924dca0d2e7782b14c3cc142426c3`.
* Archive SHA-256 `9e252ae8cdb16b8fb6ea88753d1651963520fe17b8be958e27527472cdd0970c`.
* All 18 CTest suites and seven measurement checks passed locally. The 18 suites also passed in a Clang 18.1.3 Debug build with AddressSanitizer, UndefinedBehaviorSanitizer and a 64 MiB stack. The nested savefile import test exhausted the default 8 MiB stack under sanitizers on this version and the preceding public build. See the [contributor guide](../../../CONTRIBUTING.md).
* [naptime 53de51b](https://github.com/auxtools/naptime/tree/53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679). The case names in the results come from this suite.
* [RustDream fce99e7](https://github.com/RandomDudeFromTheRim/RustDream/tree/fce99e735b1644afa62ef1a22cba8472b93a0405), Rust 1.101.0, `cargo build --locked --release`.
* [DMRun v0.1.71](https://github.com/sernseek/dmrun/tree/00cf15172177b00ab597878889410ef3ca3a46df), Rust 1.101.0, `CARGO_PROFILE_RELEASE_LTO=thin cargo build --locked --release --features jemalloc,jit -p dmrun`.
* [Mixed benchmark](https://github.com/sernseek/dmrun/blob/00cf15172177b00ab597878889410ef3ca3a46df/examples/bench/bench.dme) and [Within workloads](../../../vm/tests/bench). The [measurement tool](../../../tools/measure.py) checks the source hash for the mixed benchmark.
