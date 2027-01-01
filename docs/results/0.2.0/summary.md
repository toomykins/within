# Within 0.2.0

Within retained **810 of 810** cases that DreamDaemon 516.1684 passed in the main naptime server suite, in both test orders. The suite still reported **ERROR** on Within, for the same case as in [0.1.1](../0.1.1/summary.md).

## Compatibility

A case counts as retained when it passes on both servers with the same sequence of check locations and outcomes. The original order and a shuffled order with seed 42 gave the same totals. Only DreamMaker and DreamDaemon 516.1684 were used for this release.

| DreamDaemon | Within | Cases |
|---|---|---:|
| Pass | Pass | 810 |
| Known failure | Expected failure | 161 |
| Known failure | Unexpected pass | 32 |
| Known failure | Error | 1 |

Both servers skipped 23 cases and marked three unsupported. No [case result](cases.txt) changed from 0.1.1. The remaining error is `operators/io/infix_error_release`, described in the report of 0.1.1.

## Process CPU time

Within 0.2.0 is as fast as 0.1.1 in these workloads. The medians differ by at most 5%.

Each cell gives the median user plus system CPU time in milliseconds over five fresh processes. Lower is better. The first run of each combination warmed the caches and was excluded. All runs used logical CPU 6. The measurements include startup, loading, execution and shutdown. They exclude DreamMaker compilation.

### Within 0.2.0

| Workload | DreamDaemon | Within |
| --- | --- | --- |
| Empty world | 11.962 | 3.130 |
| Mixed loop | 747.404 | 78.694 |
| Arithmetic | 1368.441 | 80.829 |
| Procedure calls | 1918.899 | 235.582 |
| Lists | 902.203 | 112.085 |

[Individual trials for 0.2.0](cpu.txt)

### Within 0.1.1, measured again

| Workload | DreamDaemon | Within |
| --- | --- | --- |
| Empty world | 11.903 | 3.267 |
| Mixed loop | 745.993 | 78.630 |
| Arithmetic | 1368.580 | 79.197 |
| Procedure calls | 1902.577 | 233.479 |
| Lists | 907.637 | 112.725 |

[Individual trials for 0.1.1](cpu-0.1.1.txt)

The two runs followed one another. Other programs, among them a game, ran on the computer at the same time. These small programs do not predict the speed of a game.

## Bridge for the Space Station 14 launcher

All tests ran on one computer.

* Each of the two archives was unpacked beside the packaged server, in an empty home directory and without .NET on the system. The server started the bridge, the client was downloaded as the launcher does it, and a player joined and was in the world.
* The tests for accounts, and for starting, stopping and restarting the bridge, passed with both versions of OpenDream. A program stood in for the account service.
* The launcher, signed in with a real account, joined a round of /vg/station on the same computer, and so did Fugue 0.7.0 with the same account.
* At a first join to /vg/station with nothing stored, the game's files had arrived 19 seconds after joining.
* Joining from another computer with a real account, and the public list of servers, have not been tried.

## Package verification

The packaged executable is byte for byte the tested one, and a second build from a clean copy of the source gave the same file. All 11 checks in the [guest connection test](../../../game/tests/join_test.cpp) passed against the unpacked server and its example world.

## Build and inputs

* [Source 6bc44e8](https://github.com/toomykins/within/tree/6bc44e83600ea2a8f8307cfd6a91998d9a6d3d99). The server and bridge code are unchanged in the release tag.
* AMD Ryzen 9 7900X, Ubuntu 24.04.4 x86-64, GCC 13.3, CMake Release with system SQLite and libjpeg, .NET 10.0.16.
* Executable SHA-256 `a043dfee144efabc716821fa2d91f24494fcb789feb08f3c1220ba604421c627`.
* Server archive SHA-256 `d11358473e2bd30558bef09a27a2e377e4c197d0615978cee16d781faa33a71f`.
* Bridge archive `vg` SHA-256 `5795ee9ae030aabf0799d13f0e96d92d1f6f27451930d6d87330abb921f663eb`.
* Bridge archive `upstream` SHA-256 `209f456bb8f3e02f61691e95f02bbcc29e4c62febba4eef4e67d8bc499bb6ee7`.
* All 20 CTest suites and the checks of the measurement tool passed.
* [Mixed benchmark](https://github.com/sernseek/dmrun/blob/00cf15172177b00ab597878889410ef3ca3a46df/examples/bench/bench.dme) and [Within workloads](../../../vm/tests/bench). The [measurement tool](../../../tools/measure.py) checks the source hash for the mixed benchmark.
* [naptime 53de51b](https://github.com/auxtools/naptime/tree/53de51ba07cab2d1d3d3b6eaca8f1ba9d8f5a679). The case names in the results come from this suite.
