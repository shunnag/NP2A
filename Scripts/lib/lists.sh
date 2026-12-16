# Shared helpers for the NP2A scripts. Source this file; do not run it.
# Compatible with the macOS system bash (3.2).

# Repository root (the directory holding Package.swift).
NP2A_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NP2A_UPSTREAM="$NP2A_ROOT/Vendor/NP2kai"
NP2A_CORE="$NP2A_ROOT/Sources/NP2Core"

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

# np2a_die MESSAGE
np2a_die() {
	echo "error: $*" >&2
	exit 2
}

np2a_check_tree() {
	[ -f "$NP2A_ROOT/Package.swift" ] || np2a_die "Package.swift not found"
	[ -f "$NP2A_UPSTREAM/CMakeLists.txt" ] || np2a_die "Vendor/NP2kai is not checked out (git submodule update --init Vendor/NP2kai)"
	local n
	for n in UPSTREAM-SOURCES FMGEN-SOURCES DEFINES NOFMGEN-DEFINES HEADER-PATHS NOFMGEN-HEADER-PATHS; do
		[ -n "$(np2a_list "$n")" ] || np2a_die "marked array NP2A-$n missing or empty in Package.swift"
	done
}
