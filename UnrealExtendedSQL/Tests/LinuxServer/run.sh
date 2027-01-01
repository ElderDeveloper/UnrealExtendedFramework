#!/usr/bin/env bash
# Run from any directory on Linux. Requires a C++20 compiler, GNU ld and
# libsqlite3 development files. Alternatively set SQLITE_AMALGAMATION to a
# directory containing sqlite3.c and sqlite3.h. Set TMPDIR to a local volume
# supported by the Linux backend. All databases and builds are disposable.
set -euo pipefail

here=$(cd -P -- "$(dirname -- "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/esql-linux.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT

sqlite=(-lsqlite3)
if [[ -n ${SQLITE_AMALGAMATION:-} ]]; then
    "${CC:-cc}" -c "$SQLITE_AMALGAMATION/sqlite3.c" -o "$work/sqlite3.o"
    sqlite=(-I"$SQLITE_AMALGAMATION" "$work/sqlite3.o" -ldl -lm)
fi

"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror -pthread \
    -DESQL_WITH_LINUX_VFS=1 -I"$here/../../Source/ExtendedSQL/Private" \
    "$here/Probe.cpp" "${sqlite[@]}" -o "$work/probe" \
    -Wl,--wrap=pread,--wrap=pwrite,--wrap=fsync,--wrap=fdatasync

(cd -P -- "$work" && ./probe)
