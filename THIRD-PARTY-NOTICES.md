# Third-party notices

Within's own code is released under the Unlicense (see `LICENSE`). This repository contains no third-party source code,
fonts, icons or sounds, and no code from any game. The library data that DreamMaker places in the compiled test worlds is
described below.

## Dependencies not included in this repository

* **libjpeg**, optional, used to read JPEG pixels. On Ubuntu this is [libjpeg-turbo](https://libjpeg-turbo.org/).
* **SQLite** (`libsqlite3`), optional, used for `/database`. Public domain: https://www.sqlite.org/copyright.html
* **curl**, run as a separate program for `world.Export`. curl licence: https://curl.se/docs/copyright.html
* The system's C and C++ standard libraries and POSIX threads.

## Published algorithms

The following published algorithms were written anew for this project:

* MT19937 random numbers (M. Matsumoto, T. Nishimura), `vm/values.cpp`
* MD5 (RFC 1321) and SHA-1 (FIPS 180-4), `vm/hash.cpp`; SHA-256 (FIPS 180-4) and HMAC (RFC 2104), `net/link.cpp`
* DEFLATE (RFC 1951) and PNG, `vm/png.cpp` and `vm/deflate.cpp`. The compressor follows the method of zlib in order to
  produce identical output; see below
* Thomas Wang's integer hash and a table CRC, `net/resid.cpp`

## zlib

`vm/deflate.cpp` is not zlib and contains none of its source lines, but it makes the same choices as zlib's `deflate` at
compression level 6. zlib is Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler, https://zlib.net, and is
distributed under the following licence:

> This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held liable
> for any damages arising from the use of this software.
>
> Permission is granted to anyone to use this software for any purpose, including commercial applications, and to alter it
> and redistribute it freely, subject to the following restrictions:
>
> 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software. If
>    you use this software in a product, an acknowledgment in the product documentation would be appreciated but is not
>    required.
> 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original software.
> 3. This notice may not be removed or altered from any source distribution.

## Compiled test worlds

The worlds under `*/tests/data` were written for this project. Their `.dmb` and `.rsc` files were produced from those
sources by BYOND's DreamMaker. Such files contain names from BYOND's built-in library and, in many cases, a few short
procs of that library in compiled form (those of `/icon`, `/generator`, `/regex` and `/matrix`). These parts belong to BYOND and
not to this project. The `.expected` files contain the output of DreamDaemon when running the worlds.

## Compatibility with BYOND

For compatibility, Within uses the same file formats, messages, texts and constants as BYOND's programs. Examples are the
constants of the cipher, the field values of a server's first messages (`game/wire.cpp`), and the 16 bytes with which
every login of a client without an account begins (`net/login.cpp`). No source code of those programs is included.

## Names

BYOND, DreamDaemon, DreamSeeker and DreamMaker are names belonging to the owners of BYOND. They are used here solely to
describe compatibility.

The [OpenDream](https://github.com/OpenDreamProject/OpenDream) project (MIT licence) has a similar scope. It was consulted
for comparison; no code was taken from it.

## Test case names

Case names in the release measurements come from [naptime](https://github.com/auxtools/naptime).

MIT License

Copyright (c) 2026 Sophie Wallace

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
