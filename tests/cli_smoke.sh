#!/bin/sh
# cli_smoke.sh - end-to-end check of pypi_admin against a scratch data root.
#
#   tests/cli_smoke.sh [path/to/pypi_admin]
#
# POSIX sh only. Creates a temporary data root, drops fake distributions in
# incoming/, arranges them, builds the index, and checks the results.

set -eu

ADMIN=${1:-bin/pypi_admin}
ROOT=$(mktemp -d "${TMPDIR:-/tmp}/pypi-smoke.XXXXXX")
trap 'rm -rf "$ROOT"' EXIT INT TERM
FAILED=0

fail() {
	echo "cli_smoke: FAIL: $*" >&2
	FAILED=1
}

expect_file() {
	[ -f "$1" ] || fail "missing $1"
}

expect_grep() {
	grep -q -- "$1" "$2" || fail "'$1' not found in $2"
}

"$ADMIN" -q -r "$ROOT" init
expect_file "$ROOT/simple/index.html"
expect_file "$ROOT/simple/index.json"

printf 'wheel contents' > "$ROOT/incoming/friendly_bard-1.0-py3-none-any.whl"
printf 'sdist contents' > "$ROOT/incoming/Friendly.Bard-1.0.tar.gz"
printf 'other project' > "$ROOT/incoming/other-2.0.tar.gz"
printf 'not a package' > "$ROOT/incoming/README.txt"
printf 'partial upload' > "$ROOT/incoming/.upload-in-progress"

# README.txt cannot be arranged, so the command must report failure
if "$ADMIN" -q -r "$ROOT" arrange 2>/dev/null; then
	fail "arrange should fail on README.txt"
fi
expect_file "$ROOT/packages/friendly-bard/friendly_bard-1.0-py3-none-any.whl"
expect_file "$ROOT/packages/friendly-bard/Friendly.Bard-1.0.tar.gz"
expect_file "$ROOT/packages/other/other-2.0.tar.gz"
expect_file "$ROOT/incoming/README.txt"
expect_file "$ROOT/incoming/.upload-in-progress"

# an existing file is never replaced
printf 'impostor' > "$ROOT/incoming/other-2.0.tar.gz"
if "$ADMIN" -q -r "$ROOT" arrange "$ROOT/incoming/other-2.0.tar.gz" 2>/dev/null; then
	fail "arrange replaced an existing file"
fi
expect_grep 'other project' "$ROOT/packages/other/other-2.0.tar.gz"

printf 'metadata' > "$ROOT/packages/friendly-bard/friendly_bard-1.0-py3-none-any.whl.metadata"

"$ADMIN" -q -r "$ROOT" index
expect_grep '<a href="friendly-bard/">friendly-bard</a>' "$ROOT/simple/index.html"
expect_grep '<a href="other/">other</a>' "$ROOT/simple/index.html"
expect_grep '"projects":\[{"name":"friendly-bard"},{"name":"other"}\]' "$ROOT/simple/index.json"
expect_file "$ROOT/simple/friendly-bard/index.html"
expect_file "$ROOT/simple/friendly-bard/index.json"
expect_grep 'data-core-metadata="sha256=' "$ROOT/simple/friendly-bard/index.html"

# the published digest must match an independent implementation
if command -v sha256sum >/dev/null 2>&1; then
	DIGEST=$(sha256sum "$ROOT/packages/friendly-bard/friendly_bard-1.0-py3-none-any.whl" | cut -d' ' -f1)
	expect_grep "friendly_bard-1.0-py3-none-any.whl#sha256=$DIGEST" "$ROOT/simple/friendly-bard/index.html"
	ADMIN_DIGEST=$("$ADMIN" hash "$ROOT/packages/other/other-2.0.tar.gz" | cut -d' ' -f1)
	REFERENCE=$(sha256sum "$ROOT/packages/other/other-2.0.tar.gz" | cut -d' ' -f1)
	[ "$ADMIN_DIGEST" = "$REFERENCE" ] || fail "hash command disagrees with sha256sum"
fi

# no temporary files may be left behind by the atomic writes
if find "$ROOT/simple" -name '.*.tmp.*' | grep -q .; then
	fail "temporary files left in simple/"
fi

[ "$("$ADMIN" normalize Friendly.Bard)" = "friendly-bard" ] || fail "normalize"

# configuration files
printf '[server]\nport = 9000\n\n[storage]\nroot = "%s"\n' "$ROOT" > "$ROOT/config.toml"
"$ADMIN" -c "$ROOT/config.toml" config > "$ROOT/effective.toml" || fail "config: valid file rejected"
expect_grep '^port = 9000$' "$ROOT/effective.toml"
expect_grep "^root = \"$ROOT\"\$" "$ROOT/effective.toml"
"$ADMIN" -q -c "$ROOT/config.toml" list | grep -q friendly-bard || fail "config: storage.root not used"
printf '[server]\nprot = 9000\n' > "$ROOT/typo.toml"
if "$ADMIN" -c "$ROOT/typo.toml" config >/dev/null 2>"$ROOT/stderr"; then
	fail "config: unknown key accepted"
fi
expect_grep 'prot' "$ROOT/stderr"
printf '[server]\nport = 9000\nport = 9001\n' > "$ROOT/broken.toml"
if "$ADMIN" -c "$ROOT/broken.toml" config >/dev/null 2>"$ROOT/stderr"; then
	fail "config: invalid TOML accepted"
fi
expect_grep 'broken.toml:3:1: key "port" is defined more than once' "$ROOT/stderr"
"$ADMIN" inspect friendly_bard-1.0-py3-none-any.whl | grep -q 'filetype:  bdist_wheel' || fail "inspect"

if [ "$FAILED" -ne 0 ]; then
	exit 1
fi
echo "cli_smoke: all checks passed"
