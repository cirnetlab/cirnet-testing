#!/usr/bin/env bash
set -euo pipefail

# Resolve this checkout independently of the current terminal directory.
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
runtime="$HOME/.local/share/CIRNET/runtime"
jobs="${CIRNET_BUILD_JOBS:-2}"

if (( EUID == 0 )); then
    printf '%s\n' 'Run this script as your normal user, without sudo.' >&2
    exit 1
fi
if [[ ! $jobs =~ ^[1-9][0-9]*$ ]]; then
    printf '%s\n' 'CIRNET_BUILD_JOBS must be a positive integer.' >&2
    exit 2
fi
for tool in git pwsh cargo cmake install sha256sum cmp; do
    command -v "$tool" >/dev/null || { printf 'Missing tool: %s\n' "$tool" >&2; exit 2; }
done
revision=$(git -C "$repo" rev-parse --verify 'HEAD^{commit}')

# The registered Storage profile owns the permanent build record.
artifact=$(env -u CIRNET_STORAGE -u CIRNET_LOCAL_STORAGE_ROOT \
    -u CIRNET_ARTIFACTS_DIR -u CIRNET_ARTIFACTS_SESSION \
    -u CIRNET_ARTIFACTS_CONTEXT -u CIRNET_ARTIFACTS_TASK_KEY \
    -u NETCIRCUIT_ARTIFACTS_DIR -u NETCIRCUIT_ARTIFACTS_SESSION \
    -u NETCIRCUIT_ARTIFACTS_CONTEXT \
    CIRNET_SCRIPT_REPO="$repo" pwsh -NoProfile -NonInteractive -Command '
        $ErrorActionPreference = "Stop"
        $reply = & (Join-Path $env:CIRNET_SCRIPT_REPO "scripts/continuity/storage.ps1") -Action AllocateArtifacts -Repository $env:CIRNET_SCRIPT_REPO -Purpose linux-dashboard-build | ConvertFrom-Json
        if ($reply.status -ne "PASS") { throw $reply.reason }
        $reply.result.directory
    ')
[[ -d "$artifact" ]] || { printf '%s\n' 'Storage allocation did not return a directory.' >&2; exit 1; }

# Build executable files on the local filesystem and archive results and logs
# in the allocated Storage session.
mkdir -p "$runtime/releases" "$artifact/logs"
stamp="$(date -u +%Y%m%dT%H%M%SZ)-$$"
scratch=$(mktemp -d "$runtime/.build-XXXXXXXX")
release="$runtime/releases/$stamp"
archive="$artifact/runtime-$stamp"
log="$artifact/logs/build-$stamp.log"
mkdir -p "$scratch/tmp"
on_exit() {
    local status=$?
    if (( status == 0 )); then
        rm -rf -- "$scratch"
    else
        printf 'Build failed. Log: %s\nLocal build directory retained: %s\n' "$log" "$scratch" >&2
    fi
    return "$status"
}
trap on_exit EXIT

printf 'Repository: %s\nRevision: %s\nStorage: %s\nLocal build: %s\n' \
    "$repo" "$revision" "$artifact" "$scratch" | tee "$log"

export TMPDIR="$scratch/tmp" TEMP="$scratch/tmp" TMP="$scratch/tmp"
export CARGO_TARGET_DIR="$scratch/cargo-target" CARGO_BUILD_BUILD_DIR="$scratch/cargo-target"
cargo build --offline --locked --release \
    --manifest-path "$repo/management/task-engine-poc/Cargo.toml" 2>&1 | tee -a "$log"
cmake -S "$repo/desktop" -B "$scratch/cmake-build" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF 2>&1 | tee -a "$log"
cmake --build "$scratch/cmake-build" --parallel "$jobs" 2>&1 | tee -a "$log"

dashboard="$scratch/cmake-build/cirnet-dashboard"
engine="$scratch/cargo-target/release/cirnet-task"
[[ -x "$dashboard" && -x "$engine" ]]

# Publish both binaries together, then update the current local release.
mkdir "$release" "$archive"
install -m 0755 "$dashboard" "$release/cirnet-dashboard"
install -m 0755 "$engine" "$release/cirnet-task"
cat "$dashboard" > "$archive/cirnet-dashboard"
cat "$engine" > "$archive/cirnet-task"
cmp -s "$dashboard" "$archive/cirnet-dashboard"
cmp -s "$engine" "$archive/cirnet-task"
printf '%s\n' "$revision" > "$release/revision.txt"
printf '%s\n' "$revision" > "$archive/revision.txt"
(cd -- "$archive" && sha256sum cirnet-dashboard cirnet-task > SHA256SUMS)
ln -s "releases/$stamp" "$runtime/.current-$stamp"
mv -Tf -- "$runtime/.current-$stamp" "$runtime/current"
printf 'Build complete.\nRuntime: %s\nArchive: %s\nLog: %s\n' "$release" "$archive" "$log" | tee -a "$log"
printf 'Run with: bash "%s/cirnet-testing-run.sh"\n' "$repo"
