# Security

Within is at an early stage and has not yet been operated as a public server. Appropriate caution is advised with regard
to both the worlds it runs and anyone able to reach its port.

## Reporting a vulnerability

Please report vulnerabilities through "Report a vulnerability" on the repository's Security tab rather than in a public
issue.

## Network exposure

* **`within_d WORLD.dmb PORT` listens on every address of the machine**, as DreamDaemon does. `-ip 127.0.0.1` restricts it
  to the local machine. A world specified with `-dmb` or `-worlddir` listens on 127.0.0.1 unless `-addr`, `-ip` or
  `-listen` specifies otherwise.
* **The number of connections per address is not limited.** Only certification requests to the BYOND hub are, to 16 at a
  time for each address. A port that is reachable by untrusted parties should be protected by a firewall or a connection
  limit.
* **Connections are not private.** Clients and server communicate using BYOND's own cipher, not TLS. It offers no
  confidentiality against a party able to read the traffic.

## Permissions of the world

* **Worlds run at the `-ultrasafe` level by default.** `-trusted` allows a world to read and write any file available to
  the user account, run programs and load native libraries. It should be used only for trusted worlds, under a dedicated
  account that owns nothing else.
* **`world.Export` can make network requests at every security level**, as in DreamDaemon. `-no-export-net` disables this.
* **A world can read the server's environment variables at every security level** through `world.GetConfig("env", name)`,
  as in DreamDaemon. Secrets should not be kept in the environment from which the server is started.

## Player identity

* **Connections from `127.0.0.1` are trusted.** Such a client is accepted under any name it gives, with or without
  `-no-hub-verify`, as in DreamDaemon. Behind a tunnel or proxy on the same machine, every player appears to connect from
  this address and could assume any key, including that of a staff member. Player connections must therefore not be routed
  through one.
* **Other players with an account are certified by `hub.byond.com`,** as they are for DreamDaemon. Within sends it the
  player's key, address and machine digest. Logins that are not certified are refused. While the hub is unreachable,
  remote players with an account cannot join; guests can. The connection to the hub is not encrypted.
* **With `-no-hub-verify`, a player with an account is treated as a guest,** and the hub is never contacted. This suits
  a server without internet access. Staff ranks and bans that go by key do not work for such players. The login is a
  credential that would allow its holder to log in elsewhere as that player. Within derives the guest number from it and
  logs no more than a short fingerprint.
* **Guest identities are not reliable.** A guest can claim the number of another and thereby take that player's place in
  the round. Bans and staff privileges should not be based on a guest key.

## Trusted bridges

`-bridge-secret FILE` allows another program to state the identity of its players: their key (always in the form
`NAME@REALM`), address and computer id.

* **The secret grants full control over identity.** Anyone who knows it can join as any player, including staff. FILE must
  be readable only by its owner.
* **The secret must be kept from the world.** A file inside the world's own directory is refused, but a world running with
  `-trusted` can read a file stored elsewhere. The secret may instead be supplied in the variable `WITHIN_BRIDGE_SECRET`,
  which is removed from the environment before the world starts.
* **Only the login is protected.** Each login proves knowledge of the secret without transmitting it, and the proof is
  valid for that login alone. The bridge does not verify which server it has reached, and traffic after the login is not
  protected. A party positioned between the two programs, or one that takes over the game's port while the game is not
  running, would gain control of the players who log in during that time. Both programs should therefore run on one
  machine whose users are trusted, or communicate through a secure tunnel.

The mechanism is documented in `net/link.h`.

## Players from the Space Station 14 launcher

`-ss14` starts the bridge of [docs/SS14.md](docs/SS14.md), a second program with a port of its own. Nothing of it runs
without that option.

* **The bridge listens on every address of the machine**, for UDP and TCP, also when `-ip` restricts the game to the local
  machine. `bindto` under `[net]` and `bind` under `[status]` in its settings change that.
* **Its players are certified by Space Station 14's account service,** which the bridge asks over HTTPS. Real
  accounts have only joined from the server's own machine; for other machines, a program stood in for that service. Players on the bridge's own machine need no account and join as
  guests; `allowlocal = false` under `[auth]` ends that. Behind a proxy or tunnel on the machine, every player is such a
  player.
* **Names are given out by the bridge.** An account keeps the key it had when it first joined, whatever it is called now.
  Staff ranks and bans should use the key that `bridge_status` shows.
* **The secret between server and bridge** is drawn anew at each start and passed through a private socket. It is on no command
  line and in no environment, file or log. It is not protected from native code that a `-trusted` world loads with `call_ext`,
  and such a world can also change the bridge's own files.
* **With `-ss14-wait`,** a program of the same user can take the place of the next server while the bridge waits, and would
  have control of its players.
* **The bridge contains a .NET runtime and other libraries** which the system's updates do not reach. They are renewed only
  with a new release of the bridge, or by building it again.

## Development options

`-topic-file FILE` is intended for development only. Each line of the file is treated as a click by the first player. It
must not be used on a production server.
