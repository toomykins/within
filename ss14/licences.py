#!/usr/bin/env python3
"""licences.py <bin/Bridge.Server of the bridge> <opendream checkout> <licences folder>: the licences of the libraries in the bridge.

Reads which packages the program was built with (OpenDreamBridgeHost.deps.json) and what each says of itself in NuGet's
cache, writes the list to <licences folder>/libraries.txt and copies the texts that come with them. Stops when one names
no licence, or one that is not known here, so that a newer OpenDream cannot bring one in unseen.
"""
import json, os, re, shutil, subprocess, sys
import xml.etree.ElementTree as ET

# Of those that say nothing, or only in a file: what the project's own repository says.
KNOWN = {
    "prometheus-net.DotNetRuntime": ("MIT", "James Luck", "https://github.com/djluck/prometheus-net.DotNetRuntime"),
    "Serilog.Sinks.Loki": ("MIT", "Copyright (c) 2017 Joseph Woodward", "https://github.com/JosephWoodward/Serilog-Sinks-Loki"),
    "SixLabors.ImageSharp": ("Six Labors Split License 1.0; Apache-2.0 for its use here, in open source software", None, None),
    "SourceGear.sqlite3": ("public domain (SQLite)", None, None),
    "Tracy-CSharp": ("MIT, with the Tracy client in it: BSD-3-Clause, see common/Tracy.txt",
                     "Copyright (c) 2022 clibequilibrium", "https://github.com/clibequilibrium/Tracy-CSharp, https://github.com/wolfpld/tracy"),
    "VorbisPizza": ("MIT", None, None),
}
TEXTS = {"MIT": "MIT.txt", "Apache-2.0": "Apache-2.0.txt", "BSD-3-Clause": "", "ISC": "", "MIT OR Apache-2.0": "MIT.txt",
         "MPL-2.0": ""}
SOURCES = {"SpaceWizards.NetSerializer": "MPL-2.0: https://mozilla.org/MPL/2.0/, the source code is at the address above"}
HEAD = """Libraries in this folder's programs, from NuGet. The texts of the MIT and Apache licences are in common/, and what a
package brought along is in a folder of its name. The .NET runtime, OpenDream, RobustToolbox and Lidgren are not listed
here: see the folders beside this file.
"""

# Its package does not bring it along
TRACY = """Tracy Profiler (https://github.com/wolfpld/tracy) is licensed under the
3-clause BSD license.

Copyright (c) 2017-2025, Bartosz Taudul <wolf@nereid.pl>
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the <organization> nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL <COPYRIGHT HOLDER> BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
"""

host, checkout, to = sys.argv[1:]
cache = os.environ.get("NUGET_PACKAGES") or subprocess.run(
    ["dotnet", "nuget", "locals", "global-packages", "--list"], capture_output=True, text=True, check=True).stdout.split(": ", 1)[1].strip()
with open(host + "/OpenDreamBridgeHost.deps.json", encoding="utf-8") as f:
    packages = sorted(k for k, v in json.load(f)["libraries"].items() if v["type"] == "package")
if not packages:
    sys.exit("licences.py: OpenDreamBridgeHost.deps.json names no packages")
out, bad = [HEAD], []
for package in packages:
    name, version = package.split("/")
    folder = f"{cache}/{name}/{version}".lower().replace(cache.lower(), cache, 1)
    meta = {e.tag.split("}")[1]: e for e in ET.parse(f"{folder}/{name.lower()}.nuspec").getroot()[0]}
    text = lambda tag: (meta[tag].text or "").strip() if tag in meta else ""
    licence, owner, url = KNOWN.get(name, (None, None, None))
    if not licence:
        licence = text("license") if "license" in meta and meta["license"].get("type") == "expression" else ""
        if "apache.org/licenses/LICENSE-2.0" in text("licenseUrl"):
            licence = "Apache-2.0"
        if licence not in TEXTS:
            bad.append(f"{package}: {licence or text('licenseUrl') or 'no licence named'}")
    repository = meta["repository"].attrib if "repository" in meta else {}
    if "url" in repository:  # a commit alone says nothing
        url = url or " ".join(filter(None, (repository["url"], repository.get("commit"))))
    url = url or text("projectUrl")
    if not url:
        bad.append(f"{package}: no address named")
    out.append(f"{name} {version}\n  {licence}\n  {owner or text('copyright') or text('authors')}\n  {url}")
    if name in SOURCES:
        out.append("  " + SOURCES[name])
    for f in sorted(os.listdir(folder)):
        if re.match(r"(licen[cs]e|third.?party.?notices|notice)", f, re.I):
            os.makedirs(f"{to}/{name}", exist_ok=True)
            shutil.copyfile(f"{folder}/{f}", f"{to}/{name}/{f}")
if bad:
    sys.exit("licences.py: look at the licence of:\n" + "\n".join(bad))
os.makedirs(to + "/common", exist_ok=True)
for f in sorted(set(filter(None, TEXTS.values()))):
    shutil.copyfile(f"{checkout}/RobustToolbox/Resources/EngineLicenses/{f}", f"{to}/common/{f}")
if any(p.startswith("Tracy-CSharp/") for p in packages):
    with open(to + "/common/Tracy.txt", "w", encoding="utf-8") as f:
        f.write(TRACY)
with open(to + "/libraries.txt", "w", encoding="utf-8") as f:
    f.write("\n".join(out) + "\n")
