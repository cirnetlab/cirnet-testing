#!/usr/bin/env bash
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
runtime="$HOME/.local/share/CIRNET/runtime"
if (( EUID == 0 )); then
    printf '%s\n' 'Run this script as your normal user, without sudo.' >&2
    exit 1
fi
for tool in git pwsh; do
    command -v "$tool" >/dev/null || { printf 'Missing tool: %s\n' "$tool" >&2; exit 2; }
done

# Prefer the last published build and support the existing flat runtime.
release="$runtime/current"
if [[ ! -x "$release/cirnet-dashboard" || ! -x "$release/cirnet-task" ]]; then
    release="$runtime"
fi
if [[ ! -x "$release/cirnet-dashboard" || ! -x "$release/cirnet-task" ]]; then
    printf 'No built Dashboard found. First run: bash "%s/cirnet-testing-build.sh"\n' "$repo" >&2
    exit 1
fi
revision=$(git -C "$repo" rev-parse --verify 'HEAD^{commit}')
if [[ -f "$release/revision.txt" ]]; then
    built_revision=$(<"$release/revision.txt")
    if [[ "$built_revision" != "$revision" ]]; then
        printf 'Warning: binary was built at %s; checkout is now %s. Rebuild if needed.\n' "$built_revision" "$revision" >&2
    fi
fi

# Use the saved Storage profile and local temporary directory for Qt.
mkdir -p "$runtime/tmp"
exec env -u CIRNET_STORAGE -u CIRNET_LOCAL_STORAGE_ROOT \
    -u CIRNET_ARTIFACTS_DIR -u CIRNET_ARTIFACTS_SESSION \
    -u CIRNET_ARTIFACTS_CONTEXT -u CIRNET_ARTIFACTS_TASK_KEY \
    -u NETCIRCUIT_ARTIFACTS_DIR -u NETCIRCUIT_ARTIFACTS_SESSION \
    -u NETCIRCUIT_ARTIFACTS_CONTEXT \
    TMPDIR="$runtime/tmp" TEMP="$runtime/tmp" TMP="$runtime/tmp" \
    "$release/cirnet-dashboard" \
    --repository "$repo" --revision "$revision" \
    --engine "$release/cirnet-task" --pwsh "$(command -v pwsh)" "$@"
