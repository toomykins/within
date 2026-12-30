# Within 0.1.0

Within retained **810 of 810** cases that DreamDaemon 516.1684 passed in the main naptime server suite. The suite still reported **ERROR** on Within. One case exposed a difference in reference counts after an output operation failed.

Compared with the baseline, two failures now match DreamDaemon’s expected failures. DMRun with JIT used the least CPU time on the mixed loop in both runs. This experimental release is intended for local evaluation.

## Compatibility

Each pair of servers loaded the same world compiled by the indicated DreamMaker version. A case counts as retained when it passes on both servers with the same sequence of check locations and outcomes. The original order and a shuffled order with seed 42 gave the same totals.

| DreamMaker and DreamDaemon | Stock passes | Retained by Within | Missing |
|---|---:|---:|---:|
| 516.1667 | 763 | 756 | 7 |
| **516.1684** | **810** | **810** | **0** |
| 516.1689 | 838 | 823 | 15 |

Within reports version 516.1684. Other compiler versions enable different cases, and a mismatch between compiler and runtime affects how naptime recognizes known failures. See the [totals by build and order](comparisons.txt).

### Primary reference, 516.1684

Both servers made 12,541 checks across 1,004 executed cases in each order. Another 23 cases were skipped and three were unsupported. DreamDaemon reported NEUTRAL. Within recorded zero ordinary failures and one error.

| DreamDaemon | Within | Cases |
|---|---|---:|
| Pass | Pass | 810 |
| Known failure | Expected failure | 154 |
| Known failure | Unexpected pass | 39 |
| Known failure | Error | 1 |

The 39 unexpected passes satisfy the assertions but can differ from behavior a game relies on. In `operators/io/infix_error_release`, both servers reported three uncaught errors. One tick later, the output list had three additional references on DreamDaemon and none on Within. This difference remains open.

Only two case outcomes changed from the [previous baseline](../33549a3/summary.md) in either order. Both moved from FAIL to XFAIL, matching a known failure on DreamDaemon. See the [individual results](cases.txt).

* `icons/file/jpeg_dimensions` now returns the requested pixel colors while reporting zero dimensions.
* `math/random/generator_edges` now reports invalid generator division through `world.Error` and returns null. With the other two compiler versions the suite classifies the operation as an error.

A separate regression world checks that a saved list iterator sees null after an object is deleted and retains a live value when only the list entry is removed.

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

The host was shared. Other activity increased during the initial run. The repeat began when load fell, and utilization varied during both runs. These results describe the workloads on this machine. Changes from the earlier baseline cannot be attributed to the release.

Each trial produced the expected printed result. The list checksum has limited printed precision. The mixed loop runs one million iterations. The other three nonempty workloads run in 30 chunks separated by sleeps. The trial files include elapsed time and the warm-up in round zero.

DreamDaemon 516.1684, Within and RustDream used the same compiled worlds. DMRun used the same source with fast headless ticks, a warm parse cache and next-round warming disabled. The timings include JIT costs. The comparison with RustDream and DMRun in this release covers CPU time only. DMRun v0.1.71 could not compile the original naptime suite in the [earlier comparison](../33549a3/summary.md#separate-source-comparison-5161689).

## Package verification

The executable extracted from the Linux x86-64 archive matched the measured binary byte for byte. All 11 checks in the [guest connection test](../../../game/tests/join_test.cpp) passed on the bundled example world. The server started on loopback, accepted a guest, delivered the greeting, logged the disconnect and exited normally. A separate start with the documented command also shut down cleanly on Ctrl+C.

## Game-specific observations for /vg/station

This run checked whether two clients saw consistent movement, inventory changes and chat, and whether reconnecting restored the same character. The observations apply to the game and configuration below.

Two guests used [Fugue 0.6.1](https://github.com/toomykins/fugue/releases/tag/v0.6.1) on Box Station in /vg/station revision `f42ed2876a58adeb3d678fc57d3db6a4cf8b2443`. Both set the Assistant preference to High and entered the round at its start.

1. Both players exchanged local speech. One dropped an electrical toolbox and moved away. The second player saw the movement, picked up the box, opened it and equipped its insulated gloves.
2. The first player examined the second to confirm the equipment, walked through an airlock and returned. Both clients showed the movement.
3. The second player reconnected on the same tile with the same equipment. The first received the next line of speech.

Across three connections the clients recorded 13,325 incoming frames, 1,530 outgoing frames and zero bad checksums. The [ten 30-second samples](ticks.txt) cover five minutes after the players spawned, including the reconnect.

| Measurement | Result |
|---|---:|
| Ticks exceeding the 90 ms budget | 15 of 3,330 (0.45%) |
| Mean tick time, weighted by tick count | 6.54 ms |
| Median tick time across intervals | 1.72–2.33 ms |
| 95th percentile across intervals | 27.06–36.23 ms |
| Longest tick | 178.07 ms |
| Mean server CPU use as a share of one core | About 7.25% |
| Peak server resident memory | 1,161 MiB |

The ranges use the median and 95th percentile reported for each interval. Overall percentiles require individual tick times. The clients used software rendering and silent audio on the same host as the server and other tests. All connections used loopback. The test did not cover a full round, real accounts, remote latency or player capacity.

### Configuration and game errors

The server loaded the original compiled world and resources with 64-bit rust-g. The test directory included a lowercase copy of `laundromat.dmm` for a case-sensitive path and omitted `MEDIA_BASE_URL` because the service was offline. The feedback database and some configuration files were unavailable. The test used the original DM code.

The server logged five runtime messages before round start and a caught HUD cleanup exception after reconnect. The final counters showed six faults and zero VM defects. DreamDaemon also reported the missing map fields and guest preference errors. Smaller tests reproduced the glove constructor error and the HUD exception on both servers. Those tests leave the timing of object deletion in a full round unverified.

## Build and inputs

* [Server source 447abf5](https://github.com/toomykins/within/tree/447abf52f623f5bfb1bf4e717d06b365240a7db4). Subsequent commits through this release cover documentation and measurements.
* AMD Ryzen 9 7900X, Ubuntu 24.04.4 x86-64, GCC 13.3, CMake Release with system SQLite and libjpeg.
* Executable SHA-256 `e009b39185ce4a1b6c7da588886fca660c7924dca0d2e7782b14c3cc142426c3`.
* Archive SHA-256 `9e252ae8cdb16b8fb6ea88753d1651963520fe17b8be958e27527472cdd0970c`.
* All 18 CTest suites and seven measurement checks passed locally. The 18 suites also passed in a Clang 18.1.3 Debug build with AddressSanitizer, UndefinedBehaviorSanitizer and a 64 MiB stack. The nested savefile import test exhausted the default 8 MiB stack under sanitizers on this version and the preceding public build. See the [contributor guide](../../../CONTRIBUTING.md).
* [naptime 53de51b](https://github.com/auxtools/naptime/tree/53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679). The case names in the results come from this suite.
* [RustDream fce99e7](https://github.com/RandomDudeFromTheRim/RustDream/tree/fce99e735b1644afa62ef1a22cba8472b93a0405), Rust 1.101.0, `cargo build --locked --release`.
* [DMRun v0.1.71](https://github.com/sernseek/dmrun/tree/00cf15172177b00ab597878889410ef3ca3a46df), Rust 1.101.0, `CARGO_PROFILE_RELEASE_LTO=thin cargo build --locked --release --features jemalloc,jit -p dmrun`.
* [Mixed benchmark](https://github.com/sernseek/dmrun/blob/00cf15172177b00ab597878889410ef3ca3a46df/examples/bench/bench.dme) and [Within workloads](../../../vm/tests/bench). The [measurement tool](../../../tools/measure.py) checks the source hash for the mixed benchmark.
