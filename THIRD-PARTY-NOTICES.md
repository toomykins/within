# Third-party notices

Within's own code is released under the Unlicense (see `LICENSE`). Outside of `ss14/`, this repository contains no
third-party source code. It contains no fonts, icons or sounds of others, and no code from any game. The library data that DreamMaker places in the compiled test worlds is
described below.

## Dependencies not included in this repository

* **libjpeg**, optional, used to read JPEG pixels. On Ubuntu this is [libjpeg-turbo](https://libjpeg-turbo.org/).
* **SQLite** (`libsqlite3`), optional, used for `/database`. Public domain: https://www.sqlite.org/copyright.html
* **curl**, run as a separate program for `world.Export`. curl licence: https://curl.se/docs/copyright.html
* The system's C and C++ standard libraries and POSIX threads.

The bridge for the Space Station 14 launcher has more; see below.

## The bridge for the Space Station 14 launcher (`ss14/`)

### In this repository

* **Fugue**, `ss14/fugue/`: parts of https://github.com/toomykins/fugue, a project of Within's own author and under the
  Unlicense as well. These files in it are others' work:
  * `audio/third_party/stb_vorbis.c`, an Ogg Vorbis decoder, version 1.22, by Sean Barrett (http://nothings.org/stb_vorbis/).
    Its setup has been hardened against damaged files; the changes are marked "Fugue:". Copyright (c) 2017 Sean Barrett.
    MIT or public domain, at the user's choice; both texts are at the end of the file.
  * `audio/third_party/dr_mp3.h`, an MP3 decoder, version 0.7.5, by David Reid (https://github.com/mackron/dr_libs), based on
    minimp3 (https://github.com/lieff/minimp3, CC0). Copyright 2023 David Reid. Public domain or MIT No Attribution, at the
    user's choice; both texts are at the end of the file.
  * `model/gomath.h`, and the reading of HTML entities in `model/htmltext.cpp`: rewritten in C++ from the standard library of
    Go. Copyright 2009 The Go Authors, BSD-3-Clause, with this text:

```
Copyright 2009 The Go Authors.

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:

   * Redistributions of source code must retain the above copyright notice, this list of conditions and the
     following disclaimer.
   * Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
     following disclaimer in the documentation and/or other materials provided with the distribution.
   * Neither the name of Google LLC nor the names of its contributors may be used to endorse or promote products
     derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

* **OpenDream**, `ss14/overlay-vg.patch` and `ss14/overlay-upstream.patch`: changes to files of
  https://github.com/OpenDreamProject/OpenDream and https://github.com/vgstation-coders/OpenDream, with some of their lines.
  Copyright (c) 2020 wixoa. MIT.

### Fetched by `ss14/build.sh`, and part of the bridge that is offered for download

The folder `licences` of the built bridge holds the texts, and `VERSION` the exact commits.

* **OpenDream** (either of the two above), MIT, and with it the fonts Noto Sans (Copyright 2012 Google Inc., Apache-2.0) and, in
  /vg/station's version, Boxfont Round (public domain, CC0).
* **RobustToolbox**, https://github.com/space-wizards/RobustToolbox. MIT for contributions after 13 March 2019, **GPLv3 for
  older ones**, except where their author has agreed to MIT; its assets are under CC BY-SA 3.0. The built bridge leaves out the
  engine's pictures, fonts and instruments. Whoever passes the built bridge on has to offer the source code of what is in
  it as well: this repository, and the commits named in `VERSION`.
* **Lidgren.Network**, as changed by Space Wizards. Copyright (c) 2015 lidgren, 2026 Space Station 14
  Contributors. MIT.
* **The .NET runtime**, Copyright (c) .NET Foundation and Contributors. MIT, with notices of its own.
* **Libraries from NuGet.** `ss14/licences.py` lists each with its licence and source in `licences/libraries.txt`, and stops
  the build at one whose licence it does not know. They are under the MIT, Apache-2.0, BSD-3-Clause and ISC licences,
  with these exceptions:
  * SpaceWizards.NetSerializer, MPL-2.0 (https://mozilla.org/MPL/2.0/). Its source code is at
    https://github.com/space-wizards/SpaceWizards.NetSerializer.
  * SixLabors.ImageSharp, Six Labors Split License, which grants the terms of Apache-2.0 for use in open source software.
  * SQLite, public domain.

libpng, libjpeg-turbo, ICU, OpenSSL and zlib are used from the system and are not included.

Space Station 14 is a name of its owners. This project is not affiliated with Space Wizards Federation, OpenDream or
/vg/station.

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
for comparison. No code was taken from it for the server; the bridge in `ss14/` is built on it, as described above.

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
