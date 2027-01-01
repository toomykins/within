# Within

Within is a server for BYOND worlds, written in C++20 for Linux. It loads a compiled world (`.dmb` and `.rsc`), executes
it and serves it to BYOND 516 clients, in the manner of DreamDaemon. A BYOND installation is not required.

Within is an unofficial project and is not affiliated with BYOND. It does not include a game; the operator supplies a
compiled world.

## Repository contents

This repository contains no source code or program files of BYOND. The compiled test worlds (`.dmb` and `.rsc`) were
produced from sources in this repository by BYOND's compiler, DreamMaker. They therefore contain what DreamMaker places
in every world: names from its built-in library and, in many cases, a few short procs of that library in compiled form.

## Project status

[Within 0.2.0 for Linux x86-64](https://github.com/toomykins/within/releases/tag/v0.2.0) is an experimental
prerelease. The archive includes a small example world and instructions for running it locally. See the
[compatibility results and CPU timings](docs/results/0.2.0/summary.md), and the
[game sample](docs/results/0.1.1/summary.md#local-multiplayer-sample) of 0.1.1.

Within is at an early stage of development. It runs [/vg/station](https://github.com/vgstation-coders/vgstation13), a
large Space Station 13 codebase, and test rounds have been played with [Fugue](https://github.com/toomykins/fugue) as
the client. It has not yet been used to host a public server. Differences from DreamDaemon should be expected; the most
useful report is one that includes a small world demonstrating the difference.

Within has been tested with worlds compiled by DreamMaker 516.1684 and compared with DreamDaemon 516.1684, on x86-64
Linux with GCC 13. The test suite also passed with Clang 18 under AddressSanitizer and UndefinedBehaviorSanitizer.

An optional bridge lets players of the Space Station 14 launcher join the same game, with a client that the server gives
them. It is a separate download, described in [docs/SS14.md](docs/SS14.md). Players with a real account have joined from
the server's own machine. Joining from another machine has only been tried with a stand-in for the account service.

### Known limitations

* Only Linux on x86-64 is supported.
* Players with a BYOND account are certified by `hub.byond.com`, as with DreamDaemon. While it cannot be reached, only
  guests can join. Please read [SECURITY.md](SECURITY.md) before opening a port.
* Worlds are not announced on the BYOND hub, so players must be given the server's address. Within reports this at
  startup unless `-invisible` is given.
* Savefiles are stored on disk beside the world in DreamDaemon's own format. Each server can read files written by the
  other.
* `call_ext` loads 64-bit libraries only, and functions that use the `byond:` calling convention are refused. Libraries
  built for DreamDaemon are 32-bit and must be rebuilt.
* The `_dm_db_*` procs, which DreamDaemon provides for MySQL, do not establish a connection. `/database`, which uses
  SQLite, is supported.
* DM code runs on a single thread. Networking runs on a separate thread, and `del()` uses up to seven more to find the
  references that remain.
* Within does not compile DM. DreamMaker is required for that purpose.

## Building

The build requires a C++20 compiler, CMake 3.20 or later, and Ninja. The SQLite
development files enable `/database`. The libjpeg development files enable JPEG pixel reads, which can be
disabled with `-DWITHIN_JPEG=OFF`. Both libraries are optional. `world.Export` runs `curl` as a separate program.

```bash
sudo apt-get install build-essential cmake ninja-build libsqlite3-dev libjpeg-dev curl
cmake -G Ninja -S . -B build
ninja -C build
ctest --test-dir build --output-on-failure
```

The tests require neither a BYOND installation nor any network access beyond the loopback interface.

## Running a world

`within_d` accepts DreamDaemon's command line. A small example world is included:

```bash
build/within_d game/tests/data/hello.dmb 5100 -invisible
```

Clients can then connect to `byond://127.0.0.1:5100`. As with DreamDaemon, **this form listens on every address of the
machine**. Read [SECURITY.md](SECURITY.md) beforehand, or add `-ip 127.0.0.1`. The world's `.rsc` file is expected in the
same directory as its `.dmb` file.

Scripts that start DreamDaemon need only the new program name, or a symbolic link with the old one:

```bash
ln -s "$PWD/build/within_d" DreamDaemon
./DreamDaemon game/tests/data/hello.dmb 5100 -trusted -invisible -log hello.log -params "a=1&b=2"
```

As with DreamDaemon, a game that writes files, such as a Space Station 13 server, requires `-trusted` or `-safe`. The
signal SIGUSR1 reboots the world.

`within_d -help` lists all options.

### DreamDaemon options

| Option | Description |
|---|---|
| `WORLD.dmb`, followed by the port | The world, with or without the `.dmb` extension, and its port. If the port is omitted or 0, any free port is used |
| `-ultrasafe`, `-safe`, `-trusted` | The security level of the world. The default is `-ultrasafe`; if several are given, the strictest applies |
| `-port N`, `-ports RANGE`, `-ip ADDRESS` | The port and address on which to listen |
| `-cd DIR` | The working directory, relative to the world's directory |
| `-params DATA` | The value of `world.params`. Repeated options are combined |
| `-log FILE`, `-logself` | Writes the server's output to a file in the world's directory |
| `-invisible`, `-public`, `-private` | Sets `world.visibility`; there is no other effect |
| `-once` | Exits when the last player has left |
| `-quiet`, `-nologdates`, `-verbose`, `-core`, `-version` | As in DreamDaemon |
| `-close`, `-map-threads N`, `-nowebclient`, `-webclient`, `-trace`, `-unsafe_diag`, `-profile` without a file | Accepted without effect; a message states this |
| `-cgi`, `-console`, `-home`, `-suid`, `-suidself` | Refused |

### Additional options

| Option | Description |
|---|---|
| `-listen HOST:PORT`, `-addr HOST` | The address on which to listen. IPv6 is supported (`[::]:PORT`) |
| `-no-hub-verify` | Lets remote players with a BYOND account in as guests. By default `hub.byond.com` certifies each of them, and those it does not certify are refused (`-hub-verify`) |
| `-bridge-secret FILE` | Accepts player identities from a bridge that knows the secret in FILE. The world's requests to byond.com about those players are answered locally |
| `-ss14 [PORT]` | Starts the bridge for players of the Space Station 14 launcher on PORT (default 1212, UDP and TCP). `-ss14-bridge DIR`, `-ss14-data DIR` and `-ss14-wait DUR` belong to it; see [docs/SS14.md](docs/SS14.md) |
| `-memlimit auto\|off\|NN%\|SIZE` | The limit on resident memory. `auto`, the default, is 70% of the machine's memory |
| `-worldlog off\|stderr\|stdout\|FILE`, `-worldlog-rate N` | The destination of the world's output, and the maximum number of lines per second |
| `-profile FILE` | Writes a CPU profile of the server by DM procedure and instruction. `tools/dmprofile.py` reads it. The word after `-profile` is taken as the file, so a port or a world there is refused; as the last argument, or before another option, `-profile` has no effect |
| `-no-export-net` | Prevents `world.Export` from making network requests |
| `-dmb FILE`, `-rsc FILE`, `-worlddir DIR` | Specifies the world and its resources by name, or the directory that contains a single world |

A world specified with `-dmb` or `-worlddir` listens on 127.0.0.1 only, unless another address is given.

### Intentional differences from DreamDaemon

* Options may also precede the world.
* Within exits with a message and a non-zero status if it encounters an unknown option, an invalid port number, a port
  already in use, or a working directory or log file that cannot be opened. In these cases DreamDaemon either continues
  or exits with status 0.
* SIGTERM ends the server immediately after `world.Del()`. DreamDaemon takes approximately twenty seconds longer.

## Further documentation

* [Release measurements](docs/RELEASES.md) for DM compatibility, CPU time and live server checks
* [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): the structure of the code
* [docs/SS14.md](docs/SS14.md): players from the Space Station 14 launcher
* [CONTRIBUTING.md](CONTRIBUTING.md): testing, and reporting differences from DreamDaemon
* [SECURITY.md](SECURITY.md): considerations before making a server reachable by others
* [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md): third-party work and attributions

## Licence

Within is released under the [Unlicense](LICENSE). The files listed in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)
have terms of their own, and so has what the bridge for the Space Station 14 launcher is built from.
