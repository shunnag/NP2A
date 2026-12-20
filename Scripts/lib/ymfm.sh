# shellcheck shell=bash
# Shared by patch-upstream and test-ymfm. Bash 3.2 or later.
# Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

# Build both headers in a private scratch directory. Keep the unmodified
# header pair available to the reference renderer, even with --candidate.
np2a_ymfm_headers() {
    local source="$1" patches="$2" scratch="$3"
    mkdir -p "$scratch/src" || return 1
    git init -q "$scratch" || return 1
    cp "$source"/src/ymfm_{ssg,fm}.h "$scratch/src/" || return 1
    git -C "$scratch" -c core.whitespace=cr-at-eol apply --whitespace=error-all \
        "$patches/0001-ssg-silent-clock.patch" "$patches/0002-fm-constant-level.patch" || return 1
    mv "$scratch/src/ymfm_ssg.h" "$scratch/np2_ssg.h" || return 1
    mv "$scratch/src/ymfm_fm.h" "$scratch/np2_operators.h"
}
