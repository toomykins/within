#!/bin/bash
# package.sh <folder> <version> [upstream|vg] [opendream checkout]: makes the archive of the bridge that is offered for
# download, <folder>/within-ss14-<version>-<kind>-linux-x86_64.tar.xz. It holds one folder, ss14, which belongs beside
# within_d. The rest is as for build.sh. The same sources, compilers and .NET SDK give the same archive, byte for byte,
# whatever the folders are called.
set -eo pipefail
[[ $2 && $# -le 4 ]] || { echo "usage: package.sh <folder> <version> [upstream|vg] [opendream checkout]" >&2; exit 2; }
here=$(dirname "$(realpath "$0")"); kind=${3:-upstream}; mkdir -p "$1"; to=$(realpath "$1")
name=within-ss14-$2-$kind-linux-x86_64
[[ ! -e $to/$name ]] || { echo "package.sh: $to/$name is in the way" >&2; exit 1; }
bash "$here/build.sh" "$to/$name/ss14" "$kind" "${4:-$to/$name.src}"
date=${SOURCE_DATE_EPOCH:-$(git -C "$here" log -1 --format=%ct 2>/dev/null || echo 0)}
tar -C "$to/$name" --sort=name --format=gnu --mtime="@$date" --owner=0 --group=0 --numeric-owner --mode=u=rwX,go=rX -cf - ss14 |
    xz -9 -T1 >"$to/$name.tar.xz"
cd "$to"
echo "$name.tar.xz: $(stat -c %s "$name.tar.xz") bytes, $(du -sb --apparent-size "$name/ss14" | cut -f1) unpacked"
sha256sum "$name.tar.xz"
