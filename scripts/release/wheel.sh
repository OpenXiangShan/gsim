#!/usr/bin/env bash
# Install the exact native executable through the wheel's scripts directory.
set -euo pipefail
binary=$1
version=$2
licenses=$3
if ! "$binary" --version | grep -Fx "GSIM: $version" >/dev/null; then
  echo 'GSIM version mismatch. Use a clean BUILD_DIR for a different version.' >&2
  exit 1
fi
name=xs_gsim-$version
arch=$(uname -m)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -m venv "$tmp/tools"
export PATH="$tmp/tools/bin:$PATH"
export PIP_NO_CACHE_DIR=1
python -m pip install wheel==0.48.0 auditwheel==6.8.2

info=$tmp/stage/$name.dist-info
mkdir -p "$info"
cp -R "$licenses" "$info/"
install -Dm755 "$binary" "$tmp/stage/$name.data/scripts/gsim"
cat > "$info/WHEEL" <<EOF
Wheel-Version: 1.0
Generator: gsim
Root-Is-Purelib: false
Tag: py3-none-linux_$arch
EOF
cat > "$info/METADATA" <<EOF
Metadata-Version: 2.4
Name: xs-gsim
Version: $version
Summary: GSIM FIRRTL-to-C++ compiler for Linux (x86-64 and AArch64)
Description-Content-Type: text/plain
License-File: COPYING.LESSERv3
License-File: COPYINGv3
License-File: jemalloc-COPYING

Requires glibc 2.35+ and the system C++ runtime. x86-64 requires x86-64-v3;
pip cannot check the CPU features. AArch64 targets Armv8-A.
EOF
wheel pack -d "$tmp" "$tmp/stage"
auditwheel repair --only-plat --plat "manylinux_2_35_$arch" --patcher none -w . "$tmp"/*.whl
python3 -m venv "$tmp/test"
"$tmp/test/bin/python" -m pip install --no-index --no-deps "$name-py3-none-manylinux_2_35_$arch.whl"
cmp "$binary" "$tmp/test/bin/gsim"
"$tmp/test/bin/gsim" --version
