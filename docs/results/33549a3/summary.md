# Within 33549a3

[Within 33549a3](https://github.com/toomykins/within/tree/33549a3ab8d0c8d289f616da2a84792bf5f26442) retained every passing DreamDaemon 516.1684 case in naptime's main server suite. The suite also found differences in three cases that have known failures on DreamDaemon. DMRun used the least CPU time on the mixed DM benchmark. Performance on a populated game server remains unmeasured.

This report establishes a baseline for [future releases](../../RELEASES.md). All Within results use the public source revision above.

## Compatibility

Each row uses the same compiled world on DreamDaemon, Within and RustDream. The denominator counts cases that the matching DreamDaemon passed. The numerator counts the same cases passed by the alternative server, with matching check locations and outcomes in order.

| Compiler and stock server | Stock passes | Within | RustDream |
|---|---:|---:|---:|
| 516.1667 | 763 | 756 | 602 |
| 516.1684 | 810 | **810** | 625 |
| 516.1689 | 838 | 823 | 635 |

Within reports version 516.1684. RustDream reports 516.1667. This affects the version check and how naptime classifies known failures. Different compiler versions enable different cases. The suite covers DM behavior, with no separate client rendering or compiler projects included.

### Primary reference, 516.1684

Both DreamDaemon and Within ran 12,541 checks across 1,004 executed cases. Another 23 cases were skipped and three were unsupported. DreamDaemon reported NEUTRAL and Within reported ERROR.

| DreamDaemon | Within | Cases |
|---|---|---:|
| Pass | Pass | 810 |
| Known failure | Same known failure | 152 |
| Known failure | Unexpected pass | 39 |
| Known failure | Different failure | 2 |
| Known failure | Error | 1 |

The 39 unexpected passes satisfy the test assertions but differ from stock behavior. With test order shuffled using seed 42, all Within and stock case statuses remained unchanged. RustDream retained 624 stock passes in that run, one fewer than in the original order.

Three differences reproduced when run individually.

* `icons/file/jpeg_dimensions` reported zero dimensions on both servers. DreamDaemon returned both requested corner pixels. Within returned null for both.
* `math/random/generator_edges` returned null for generator division on both servers. Only DreamDaemon reported the undefined operation to `world.Error`.
* `operators/io/infix_error_release` produced three uncaught errors on both servers. Only DreamDaemon increased the output list's reference count.

See [individual results in both orders](cases.txt) and [totals by build and engine](comparisons.txt).

### Separate source comparison, 516.1689

DMRun v0.1.71 could not parse two catch targets and a repeated variable declaration path in the unchanged suite. A separate comparison used the same adjusted sources on all four engines. In that copy, `flow/exceptions` and `compiler/vars/repeated_const_path_values` were explicitly skipped. The two catch targets used local variables and the path used one `var` segment. Verbose output and tracing were enabled in the runner. Both excluded cases pass on unmodified DreamDaemon.

| Engine | Cases retained out of 836 stock passes | Additional passes on 171 known stock failures |
|---|---:|---:|
| Within | 821 | 32 |
| DMRun with JIT | 703 | 80 |
| DMRun without JIT | 703 | 80 |
| RustDream | 633 | 30 |

Both DMRun modes reached the suite's completion marker with identical case results. Both then exited with code 1 after a savefile permission error. The adjusted comparison cannot establish that DMRun runs the original suite.

## Process CPU time

Median user plus system CPU milliseconds from five measured processes per cell. Lower is better. The first run of each combination warmed the caches and was excluded. Run order rotated on logical CPU 6.

| Workload | DreamDaemon | Within | RustDream | DMRun JIT | DMRun JIT off |
| --- | --- | --- | --- | --- | --- |
| Empty world | 13.650 | 3.009 | 3.049 | 3.160 | 2.858 |
| Mixed loop | 752.276 | 364.881 | 1121.156 | 15.740 | 159.561 |
| Arithmetic | 1377.123 | 647.304 | 1135.345 | 23.928 | 368.811 |
| Procedure calls | 1923.967 | 876.699 | 2380.711 | 13.140 | 375.645 |
| Lists | 938.891 | 382.757 | 1096.605 | 269.063 | 349.751 |

[Individual trials](cpu.txt) include the warm-ups as round zero, elapsed time and the result printed by each world. Every recorded run produced the expected output. The list checksum has limited printed precision. The arithmetic, procedure call and list workloads run in 30 chunks separated by sleeps. The mixed benchmark runs one million iterations.

DreamDaemon, Within and RustDream loaded the same stock-compiled worlds. DMRun ran the same source with fast headless ticks, a warm parse cache and next-round warming disabled. Each fresh process includes any JIT cost. RustDream printed a secondary discovery diagnostic after selecting the layout automatically and then completed the workloads. The servers differ in their startup, tick and shutdown behavior. These measurements do not establish multiplayer latency, round duration or capacity.

## Live game check

One local guest using [Fugue 0.6.1](https://github.com/toomykins/fugue/releases/tag/v0.6.1) joined a stock-compiled /vg/station world at revision `f42ed287` with a 64-bit rust-g library. At round start, job preferences returned the guest to the lobby. The guest joined as an Assistant through the late-join menu, moved east and returned west. The server recorded the movement commands. The client reported zero bad checksums in 5 minutes 59 seconds.

The isolated test used software rendering and no audio output. Twelve runtime messages involved map loading, vault selection, preferences, JSON and the jukebox. Some configuration files, external services and the feedback database were unavailable. The test did not isolate the cause of each message or cover an entire round.

## Inputs

* AMD Ryzen 9 7900X, Ubuntu 24.04.4 x86-64, GCC 13.3, CMake Release with SQLite. All 18 Within CTest suites passed.
* Within executable SHA-256 `9a17dbc58246ae7a20b9c7ecc252e6a73f06b249074225cbcb4175b9b7893403`.
* [naptime 53de51b](https://github.com/auxtools/naptime/tree/53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679). The case names in the results come from this suite.
* [RustDream fce99e7](https://github.com/RandomDudeFromTheRim/RustDream/tree/fce99e735b1644afa62ef1a22cba8472b93a0405), Rust 1.101.0, `cargo build --locked --release`.
* [DMRun v0.1.71](https://github.com/sernseek/dmrun/tree/00cf15172177b00ab597878889410ef3ca3a46df), Rust 1.101.0, `CARGO_PROFILE_RELEASE_LTO=thin cargo build --locked --release --features jemalloc,jit -p dmrun`.
* [Mixed benchmark](https://github.com/sernseek/dmrun/blob/00cf15172177b00ab597878889410ef3ca3a46df/examples/bench/bench.dme) and [Within workloads](../../../vm/tests/bench). The [measurement tool](../../../tools/measure.py) checks the source hash for the mixed benchmark.
