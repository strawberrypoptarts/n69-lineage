#!/usr/bin/env bash
# Standalone NDK cross-build of the PowerVR driver, independent of AOSP sync.
# Uses the same pinned Mesa/host shader tools as the full Android build.
set -euo pipefail
: "${GITHUB_WORKSPACE:?}" "${RUNNER_TEMP:?}"
g="$RUNNER_TEMP/n69-gpu-ndk"
mesa=/build/n69-mesa-host/src
tools=/tmp/n69-mesa-tools
sys="$g/sysroot"
out="$g/build"
mkdir -p "$g/pkgconfig" "$sys"
export PATH="$tools/bin:$PATH"
ndk=""
if [[ -d ${ANDROID_HOME:-}/ndk ]]; then
  ndk=$(find "$ANDROID_HOME/ndk" -mindepth 1 -maxdepth 1 -type d -name '27.*' | sort -V | tail -1)
fi
ndk=${ndk:-${ANDROID_NDK_LATEST_HOME:-}}
[[ -n $ndk && -x "$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android35-clang" ]]
cc="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
bash "$GITHUB_WORKSPACE/scripts/patch-mesa-android.sh" "$mesa"

cat > "$g/android.cross" <<CROSS
[binaries]
c = '$cc/aarch64-linux-android35-clang'
cpp = ['$cc/aarch64-linux-android35-clang++', '-fno-exceptions', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '-static-libstdc++']
ar = '$cc/llvm-ar'
strip = '$cc/llvm-strip'
pkg-config = ['env', 'PKG_CONFIG_LIBDIR=$g/pkgconfig:$sys/lib/pkgconfig', '/usr/bin/pkg-config']
[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'armv8'
endian = 'little'
CROSS
printf 'Name: zlib\nDescription: NDK zlib\nVersion: 1.3\nLibs: -lz\n' > "$g/pkgconfig/zlib.pc"

# Vendored libdrm is checksum-pinned by Mesa's wrap; only the cross target
# sees this static library, never the host (Ubuntu) libdrm.
wrap="$mesa/subprojects/libdrm.wrap"
url=$(sed -n 's/^source_url = //p' "$wrap")
sum=$(sed -n 's/^source_hash = //p' "$wrap")
[[ "$url" == https://* && "$sum" =~ ^[0-9a-f]{64}$ ]]
curl --fail --location --silent --show-error --retry 3 "$url" -o "$g/libdrm.tar"
printf '%s  %s\n' "$sum" "$g/libdrm.tar" | sha256sum -c -
mkdir -p "$g/libdrm-src"
tar xf "$g/libdrm.tar" -C "$g/libdrm-src" --strip-components=1
meson setup "$g/libdrm-build" "$g/libdrm-src" --cross-file "$g/android.cross" \
  --prefix "$sys" --libdir lib --default-library static --buildtype release \
  -Dintel=disabled -Dradeon=disabled -Damdgpu=disabled -Dnouveau=disabled -Dvmwgfx=disabled \
  -Dtests=false -Dman-pages=disabled -Dcairo-tests=disabled -Dvalgrind=disabled
ninja -C "$g/libdrm-build" install

# The NDK build uses Mesa's link-time Android stubs. At runtime all hardware
# buffer, nativewindow, sync and log functions are provided by Android itself.
inc="-I$sys/include -I$sys/include/libdrm"
warn="-Wno-error=unused-variable -Wno-error=unused-but-set-variable -Wno-error=unused-function -Wno-error=deprecated-declarations"
align="-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384"
meson setup "$out" "$mesa" --cross-file "$g/android.cross" --buildtype release \
  -Dplatforms=android -Dplatform-sdk-version=35 -Dandroid-stub=true -Dandroid-libbacktrace=disabled \
  -Dgallium-drivers= -Dvulkan-drivers=imagination -Dllvm=disabled -Dmesa-clc=system -Dprecomp-compiler=system \
  -Dvulkan-layers= -Dtools= -Dglx=disabled -Degl=disabled -Dgbm=disabled -Dopengl=false \
  "-Dc_args=$inc $warn" "-Dcpp_args=$inc $warn" \
  "-Dc_link_args=$align" "-Dcpp_link_args=$align"
ninja -k 0 -C "$out" src/imagination/vulkan/libvulkan_powervr_mesa.so
mkdir -p "$GITHUB_WORKSPACE/gpu-artifact"
so="$GITHUB_WORKSPACE/gpu-artifact/vulkan.powervr_mesa.so"
"$cc/llvm-strip" -o "$so" "$out/src/imagination/vulkan/libvulkan_powervr_mesa.so"
python3 - "$so" <<'PY'
import importlib.util, pathlib, sys
spec = importlib.util.spec_from_file_location("verify", "scripts/verify-images.py")
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
m.check_elf(sys.argv[1], pathlib.Path(sys.argv[1]).read_bytes())
PY
readelf --dyn-syms -W "$so" | awk '$8 ~ /^HMI(@|$)/ && $7 != "UND" { found=1 } END { exit !found }'
readelf -dW "$so"
