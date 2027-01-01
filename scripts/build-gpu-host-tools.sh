#!/usr/bin/env bash
# Mesa's G5P/PVR shaders are generated on the build host, not on the phone.
# Build the host generators from the identical pinned Mesa checkout before
# running the Android AArch64 cross build. No target LLVM is required.
set -euo pipefail
: "${GITHUB_WORKSPACE:?}"
. "$GITHUB_WORKSPACE/versions.env"
root=/build/n69-mesa-host
tools=/tmp/n69-mesa-tools
mkdir -p "$root/src"
git -C "$root/src" init -q
git -C "$root/src" fetch --depth 1 "$PVR_MESA_REPO" "$PVR_MESA_COMMIT"
git -C "$root/src" checkout -q --detach FETCH_HEAD
[[ $(git -C "$root/src" rev-parse HEAD) == "$PVR_MESA_COMMIT" ]]
export PATH="$tools/bin:/usr/lib/llvm-18/bin:$PATH"
# A cached native generator must still be executable and linkable on this
# runner. If any tool is missing, rebuild the complete, matched set.
cached=true
for generator in mesa_clc vtn_bindgen2 pco_clc pdsc_precomp; do
  if [[ ! -x "$tools/bin/$generator" ]] ||
     ! ldd "$tools/bin/$generator" > "$root/$generator.ldd" 2>&1 ||
     grep -q 'not found' "$root/$generator.ldd"; then
    cached=false
    break
  fi
done
if "$cached"; then
  echo "Using cached, checked native Mesa generators"
  exit 0
fi

cat > "$root/native.ini" <<'NATIVE'
[binaries]
c = '/usr/bin/clang-18'
cpp = '/usr/bin/clang++-18'
llvm-config = '/usr/bin/llvm-config-18'
NATIVE
meson setup "$root/build" "$root/src" --native-file "$root/native.ini" \
    --buildtype=release --prefix="$tools" --bindir=bin \
    -Dplatforms= -Dgallium-drivers= -Dvulkan-drivers= \
    -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dglx=disabled \
    -Degl=disabled -Dgbm=disabled -Dllvm=enabled -Dshared-llvm=enabled \
    -Dmesa-clc=enabled -Dinstall-mesa-clc=true -Dmesa-clc-bundle-headers=enabled \
    -Dtools=imagination -Dprecomp-compiler=enabled -Dinstall-precomp-compiler=true \
    -Dvideo-codecs= -Dbuild-tests=false -Dlmsensors=disabled
# These are all native generators selected by the PVR Meson build. Build
# and validate them here, before the expensive Android source/cache restoration.
generators=(
  src/compiler/clc/mesa_clc
  src/compiler/spirv/vtn_bindgen2
  src/imagination/pco/uscgen/pco_clc
  src/imagination/pdsc/pdsc_precomp
)
ninja -C "$root/build" -j"$(nproc)" "${generators[@]}"
for generator in "${generators[@]}"; do
  install -m755 "$root/build/$generator" "$tools/bin/${generator##*/}"
  file "$tools/bin/${generator##*/}"
  if ldd "$tools/bin/${generator##*/}" | grep -q 'not found'; then
    echo "::error::Missing host dependencies for $generator"
    exit 1
  fi
done
# Keep only the source for the target preparation; no native objects occupy
# the space used later by the restored Android build cache.
rm -rf "$root/build"
