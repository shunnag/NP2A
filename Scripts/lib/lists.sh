# Shared helpers for the NP2A scripts. Source this file; do not run it.
# Compatible with the macOS system bash (3.2).

# Repository root (the directory holding Package.swift).
NP2A_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NP2A_UPSTREAM="$NP2A_ROOT/Vendor/NP2kai"
# NeiroKit (MIDI output); absent in checkouts built with NP2A_MIDI=0.
NP2A_NEIROKIT="$NP2A_ROOT/Vendor/NeiroKit"
NP2A_YMFM="$NP2A_ROOT/Vendor/ymfm-fix"
NP2A_CORE="$NP2A_ROOT/Sources/NP2Core"
# The patched copies of upstream sources (Scripts/patch-upstream).
NP2A_PATCHED="$NP2A_CORE/patched"
# The two builds of the core, by the CPU of upstream's configuration: ia32
# (NP2Core, PC-9821 mode, upstream's np21kai) and i286 (NP2Core98, PC-9801
# mode, np2kai). The list functions below take one of them and default to
# ia32.
NP2A_CONFIGS="ia32 i286"

# np2a_list NAME
#   Prints the string literals of the array marked
#   "// BEGIN NP2A-NAME" ... "// END NP2A-NAME" in Package.swift, one per line,
#   ignoring comment lines.
np2a_list() {
	sed -n "/^\/\/ BEGIN NP2A-$1\$/,/^\/\/ END NP2A-$1\$/p" "$NP2A_ROOT/Package.swift" \
		| grep -v '^[[:space:]]*//' \
		| grep -o '"[^"]*"' \
		| tr -d '"'
}

# np2a_config_list CONFIG KIND
#   Prints the marked array NP2A-<CPU>-KIND of CONFIG (IA32 or I286), or
#   nothing for a combination that has none (the i286 core has no defines of
#   its own).
np2a_config_list() {
	case "$1/$2" in
	ia32/*) np2a_list "IA32-$2" ;;
	i286/DEFINES) ;;
	i286/*) np2a_list "I286-$2" ;;
	*) echo "error: unknown core configuration: $1 (one of: $NP2A_CONFIGS)" >&2; return 2 ;;
	esac
}

# np2a_sources [CONFIG]
#   Prints the upstream sources of a core build (default ia32) with fmgen and
#   SB16 on: NP2A-UPSTREAM-SOURCES, NP2A-IA32-SOURCES or NP2A-I286-SOURCES,
#   NP2A-FMGEN-SOURCES and NP2A-SB16-SOURCES.
np2a_sources() {
	np2a_list UPSTREAM-SOURCES
	np2a_config_list "${1:-ia32}" SOURCES || return
	np2a_list FMGEN-SOURCES
	np2a_list SB16-SOURCES
}

# np2a_patched_sources
#   Prints NP2A-PATCHED-SOURCES, the upstream sources compiled from a patched
#   copy; nothing when there is none.
np2a_patched_sources() {
	np2a_list PATCHED-SOURCES || true
}

# np2a_source_file SRC
#   Prints the file a core compiles for the upstream source SRC: the patched
#   copy when NP2A-PATCHED-SOURCES lists it, upstream's file otherwise.
np2a_source_file() {
	if [ -n "$(np2a_patched_sources | grep -xF "$1")" ]; then
		echo "$NP2A_PATCHED/$1"
	else
		echo "$NP2A_UPSTREAM/$1"
	fi
}

# np2a_defines [CONFIG]
#   Prints the core defines of a core build (default ia32) with SB16 on:
#   NP2A-DEFINES, NP2A-IA32-DEFINES for ia32, and NP2A-SB16-DEFINES.
#   NP2A-MIDI-DEFINES is left out: NP2A_MIDI is read only by the port layer,
#   never by upstream sources.
np2a_defines() {
	np2a_list DEFINES
	np2a_config_list "${1:-ia32}" DEFINES || return
	np2a_list SB16-DEFINES
	np2a_list FMGEN-DEFINES
}

# np2a_header_paths [CONFIG]
#   Prints the header search paths of a core build (default ia32), relative
#   to its target directory, in Package.swift's order: NP2A-HEADER-PATHS, then
#   NP2A-IA32-HEADER-PATHS or NP2A-I286-HEADER-PATHS.
np2a_header_paths() {
	np2a_list HEADER-PATHS
	np2a_config_list "${1:-ia32}" HEADER-PATHS
}

# np2a_core_objects [PATH...]
#   Prints the built core objects to check, one per line: NP2Core.o (the
#   ia32 core) and NP2Core98.o (the i286 core). A PATH that is a file is
#   printed as it is; a directory (a Products directory of SwiftPM's .build
#   or of Xcode's DerivedData) must hold both objects. Without a PATH, every
#   directory under .build that holds either of the two names is used, and
#   each must hold both. Prints nothing when there is none (not built yet).
#   Returns 2 with a message naming the directory when one holds only one of
#   the two: a product of a build from before the second core, to rebuild or
#   delete.
np2a_core_objects() {
	local path dirs dir missing=0
	if [ $# -gt 0 ]; then
		for path in "$@"; do
			if [ -d "$path" ]; then
				dirs="$dirs$(cd "$path" && pwd)
"
			elif [ -f "$path" ]; then
				echo "$path"
			else
				echo "error: no such object or directory: $path" >&2
				return 2
			fi
		done
	else
		dirs="$(find "$NP2A_ROOT/.build" -type f \( -name NP2Core.o -o -name NP2Core98.o \) 2>/dev/null \
			| sed 's|/[^/]*$||' | LC_ALL=C sort -u)"
	fi
	while IFS= read -r dir; do
		[ -n "$dir" ] || continue
		for path in NP2Core.o NP2Core98.o; do
			if [ -f "$dir/$path" ]; then
				echo "$dir/$path"
			else
				echo "error: $dir has no $path; each Products directory must hold both core objects (NP2Core.o and NP2Core98.o): rebuild it, or delete a stale one" >&2
				missing=1
			fi
		done
	done <<EOF
$dirs
EOF
	[ "$missing" = 0 ] || return 2
}

# np2a_die MESSAGE
np2a_die() {
	echo "error: $*" >&2
	exit 2
}

np2a_check_tree() {
	[ -f "$NP2A_ROOT/Package.swift" ] || np2a_die "Package.swift not found"
	[ -f "$NP2A_UPSTREAM/CMakeLists.txt" ] || np2a_die "Vendor/NP2kai is not checked out (git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit)"
	[ -f "$NP2A_YMFM/src/ymfm_opn.h" ] || np2a_die "git submodule update --init Vendor/ymfm-fix"
	[ -f "$NP2A_NEIROKIT/Package.swift" ] \
		|| echo "note: Vendor/NeiroKit is not checked out (git submodule update --init Vendor/NeiroKit); only NP2A_MIDI=0 builds work" >&2
	local n
	for n in UPSTREAM-SOURCES IA32-SOURCES I286-SOURCES FMGEN-SOURCES SB16-SOURCES DEFINES IA32-DEFINES SB16-DEFINES \
		MIDI-DEFINES FMGEN-DEFINES YMFM-SOURCES HEADER-PATHS IA32-HEADER-PATHS I286-HEADER-PATHS; do
		[ -n "$(np2a_list "$n")" ] || np2a_die "marked array NP2A-$n missing or empty in Package.swift"
	done
}
