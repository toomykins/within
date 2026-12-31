# Within 0.1.1

Within retained **810 of 810** cases that DreamDaemon 516.1684 passed in the main naptime server suite, in both test orders. The suite still reported **ERROR** on Within, for the same case as in [0.1.0](../0.1.0/summary.md).

## Compatibility

A case counts as retained when it passes on both servers with the same sequence of check locations and outcomes. The original order and a shuffled order with seed 42 gave the same totals. Only DreamMaker and DreamDaemon 516.1684 were used for this release.

Each server ran 12,541 checks. Both skipped 23 cases and marked three unsupported.

| DreamDaemon | Within | Cases |
|---|---|---:|
| Pass | Pass | 810 |
| Known failure | Expected failure | 161 |
| Known failure | Unexpected pass | 32 |
| Known failure | Error | 1 |

The remaining error is `operators/io/infix_error_release`. After three failed output operations, DreamDaemon retained three extra references to a list. Within retained none.

Seven [case results](cases.txt) changed from 0.1.0. Within passed these cases, which DreamDaemon fails, and now fails them in the same way. The measurement tool lists them for review because it compares with the earlier results. No case that DreamDaemon passes regressed.

* `calls/dispatch/inline_new_sleep`
* `calls/dynamic/catch_runtime`, `catch_throw` and `waitfor`
* `operators/assign/shift`, `shift_left_fallback` and `shift_right_fallback`

## Process CPU time

Within 0.1.1 used 66% to 88% less CPU time than 0.1.0 on the four nonempty workloads. The start of an empty world did not become faster.

Each cell gives the median user plus system CPU time in milliseconds over five fresh processes. Lower is better. The first run of each combination warmed the caches and was excluded. All runs used logical CPU 6. The measurements include startup, loading, execution and shutdown. They exclude DreamMaker compilation.

### Within 0.1.1

| Workload | DreamDaemon | Within |
| --- | --- | --- |
| Empty world | 15.838 | 3.634 |
| Mixed loop | 858.902 | 87.074 |
| Arithmetic | 1502.449 | 85.143 |
| Procedure calls | 2073.901 | 251.242 |
| Lists | 994.557 | 122.970 |

[Individual trials for 0.1.1](cpu.txt)

### Within 0.1.0, measured again

| Workload | DreamDaemon | Within |
| --- | --- | --- |
| Empty world | 13.185 | 2.942 |
| Mixed loop | 778.221 | 379.233 |
| Arithmetic | 1486.806 | 692.668 |
| Procedure calls | 2182.590 | 937.471 |
| Lists | 989.667 | 363.231 |

[Individual trials for 0.1.0](cpu-0.1.0.txt)

The two runs followed one another on the same shared host with variable load. DreamDaemon's medians differ by up to 17% between them, which shows the effect of the load. RustDream and DMRun were not measured for this release. These small programs do not predict the speed of a game.

## Local multiplayer sample

Scripted Fugue clients moved, talked and used things in a round of /vg/station `f42ed287`, all on one computer. The world's tick is 90 ms. Each row covers one minute.

| Clients | Median tick | Longest tick | Ticks over 90 ms | Main thread in use |
|---|---:|---:|---:|---:|
| 20 | 4.4 to 5.4 ms | 95.7 ms | 2 of 666 | 8% |
| 40 | 8.7 to 13.6 ms | 120.6 ms | 2 of 666 | 15% |
| 40, after an explosion and a hull breach | 6.0 to 9.4 ms | 140.4 ms | 5 of 666 | 15% |

The median is given as the range over six periods of ten seconds. All clients stayed connected, the server recorded no VM defects, and it used 1.2 GB of memory. The game logged 106 runtime errors of its own; most came from the scripted clients, which have no saved characters and click on things a player would not. Other work ran on the computer at the same time. The scripted clients do less than players do, so this sample does not establish player capacity.

## Package verification

The packaged executable is byte for byte the measured one, and a second build from a clean copy of the source gave the same file. All 11 checks in the [guest connection test](../../../game/tests/join_test.cpp) passed against the unpacked server and its example world, including login, greeting, logout and shutdown.

## Build and inputs

* [Server source a6c8691](https://github.com/toomykins/within/tree/a6c86914fc53db7500d2825c69e8818259ffead4). The server code is unchanged in the release tag.
* AMD Ryzen 9 7900X, Ubuntu 24.04.4 x86-64, GCC 13.3, CMake Release with system SQLite and libjpeg.
* Executable SHA-256 `456fa6f5386c126fe4790215463febf8a45e442d589542d1efbf2c4a1d6d9c07`.
* Archive SHA-256 `66d4c67e93841babda4fcddaccab53cc6285226a809931e52755c91ae40d54d4`.
* All 19 CTest suites and seven measurement checks passed. The interpreter tests also passed in a build with AddressSanitizer and UndefinedBehaviorSanitizer.
* [naptime 53de51b](https://github.com/auxtools/naptime/tree/53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679). The case names in the results come from this suite.
* [Mixed benchmark](https://github.com/sernseek/dmrun/blob/00cf15172177b00ab597878889410ef3ca3a46df/examples/bench/bench.dme) and [Within workloads](../../../vm/tests/bench). The [measurement tool](../../../tools/measure.py) checks the source hash for the mixed benchmark.
