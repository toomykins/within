# Architecture

| Directory | Contents |
|---|---|
| `core/` | Values, strings, lists, datums, atoms and the heap that owns them |
| `dmb/` | The loader for `.dmb` and `.rsc` files, and the bytecode framing table |
| `vm/` | The interpreter, the scheduler and the built-in procs |
| `net/` | Framing, the cipher, login and the non-blocking server |
| `proto/` | Typed messages with their encoders and decoders |
| `game/` | The connection between a world and its clients: the tick, sessions, and the view and its updates |
| `netclient/` | `world.Export`, by means of `curl` |
| `jpeg/` | Optional JPEG pixel decoder installed by the host |
| `sqlitedb/` | `/database`, by means of SQLite |
| `ss14/` | The optional bridge for players of the Space Station 14 launcher, and the process that watches it |

`core` and `dmb` do not depend on the other components. `vm` accesses a player's client only through the interface in
`vm/host.h`.

The server starts in `within_d.cpp`. The build places the `within_d` executable at the root of the build directory.
Two diagnostic programs accompany it. `vm/within_vmrun` runs a world without clients and prints its output.
`dmb/within_dmbdump` prints the data read by the loader.

## Values

A value occupies 8 bytes. The top byte is a tag; the remainder holds the float32 representation of a number, an id, or a
pointer to a reference-counted object. Tags use the same numbers as DreamDaemon, so `\ref` text requires no translation.
Equal strings are represented by a single object.

## Strings

Strings from the world file retain their ids and are never freed. Strings created at run time receive the next free id.

## Reference counting

Reference counts are plain integers, and an object is destroyed as soon as its last reference is released. As in
DreamDaemon, `Del()` runs before the statement that released the reference has completed. Like DreamDaemon, Within has no
cycle collector; cycles are broken with `del()`. When `del()` is applied to an object that is still referenced, all
references to it are cleared, and the search ends once the count shows that none remain. Release uses an explicit stack,
so that long chains do not overflow the native stack.

Deleting an object ends the procs it is the `src` of, one activation at a time. A proc that waits ends at once; a proc
that has called another ends when that call returns. The caller of an ended proc continues with the value of `.`. A
question that an ended proc had put to a player is withdrawn. `usr` reads null once the object it names is deleted.

## Objects and atoms

A datum stores only those variables that have been assigned; all others are read from the defaults of its type. Turfs,
areas, objs and mobs have an additional header containing their location and contents. Object ids are reused in
last-freed, first-reused order, which worlds can observe through `\ref`.

When a world starts, global variables are initialised first. Turfs and areas are then created and their `New()` procs
called. Each placed movable is then created in turn, with its `New()` proc called, and finally `/world/New` is called.

## Frames and tasks

A running proc is represented by a frame on the heap rather than on the native stack. `sleep` leaves the frame in place
and returns to the scheduler. A proc called from native code, such as `Enter()` from `Move()`, runs in a nested loop. If
it sleeps, it becomes a separate task and the native caller receives null.

Bytecode is decoded once, with its operands resolved, when a proc is first called.

## Errors

A runtime error terminates the proc in which it occurred, and the caller continues with null. The report uses the wording
and layout of DreamDaemon. An instruction or feature that the engine does not support is counted separately as a "vm
defect", which distinguishes shortcomings of Within from errors in the world. A C++ exception inside a handler terminates
the proc concerned, not the server.

## Threads

A single thread owns the heap and executes all DM code. While it deletes an object, helper threads may read the heap to
find what still refers to that object; the owning thread waits for them and makes every change itself. Network input
arrives on another thread and is queued for the next tick. In each tick, the server runs the tasks that are due, sends
each client its updates, and then processes the input received from clients.

## The bridge for the Space Station 14 launcher

`ss14/keeper.cpp` is part of `within_d`. With `-ss14` it leaves a process beside the server that starts the bridge, passes
on its output, starts it again when it fails and ends it with the server. The bridge itself is a program of its own, a
server for the OpenDream client on the RobustToolbox engine:

| Directory | Contents |
|---|---|
| `ss14/overlay/OpenDreamBridge/` | The bridge. Each player has a connection of their own to the game, and what it receives is shown on a map that only this player is on |
| `ss14/native/` | `libfugue_bridge`, a C interface over a client for BYOND servers |
| `ss14/fugue/` | That client: the parts of [Fugue](https://github.com/toomykins/fugue) that are needed, copied from its repository |
| `ss14/overlay-*.patch` | Changes to OpenDream's client, one file for each of the two versions |
| `ss14/tests/` | Its tests, and small worlds for them |

`ss14/build.sh` fetches OpenDream at a fixed commit, adds these files and makes one folder. `ss14/package.sh` makes the
archive of a release from it. Neither is part of the CMake build.
