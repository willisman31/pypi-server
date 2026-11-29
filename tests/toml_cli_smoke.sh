#!/bin/sh
# toml_cli_smoke.sh - end-to-end check of the `pypi_toml` command.
#
#   tests/toml_cli_smoke.sh [path/to/pypi_toml]
#
# POSIX sh only. Checks every command, the output formats and exit codes
# (0 ok, 1 invalid TOML or nothing at PATH, 2 usage or I/O error).

set -eu

TOML=${1:-bin/pypi_toml}
DIR=$(mktemp -d "${TMPDIR:-/tmp}/toml-smoke.XXXXXX")
trap 'rm -rf "$DIR"' EXIT INT TERM
FAILED=0

fail() {
	echo "toml_cli_smoke: FAIL: $*" >&2
	FAILED=1
}

# expect_output EXPECTED COMMAND... : stdout must equal EXPECTED, exit 0
expect_output() {
	expected=$1
	shift
	if ! actual=$("$@" 2>"$DIR/stderr"); then
		fail "$* exited non-zero: $(cat "$DIR/stderr")"
		return
	fi
	[ "$actual" = "$expected" ] || fail "$*: expected '$expected', got '$actual'"
}

# expect_exit CODE COMMAND... : exit status must be CODE
expect_exit() {
	code=$1
	shift
	set +e
	"$@" >"$DIR/stdout" 2>"$DIR/stderr"
	actual=$?
	set -e
	[ "$actual" -eq "$code" ] || fail "$*: expected exit $code, got $actual"
}

cat > "$DIR/good.toml" <<'EOF'
title = "demo"
owner.name = "Tom"
ratio = 0.1
when = 1979-05-27T07:32:00Z
"spaced key" = [1, 2]

[server]
port = 8080
hosts = ["a", "b"]

[[users]]
name = "alice"

[[users]]
name = "bob"
EOF

printf 'a = 1\nb = 2\na = 3\n' > "$DIR/duplicate.toml"
printf 'x = "\\q"\n' > "$DIR/escape.toml"

# check
expect_exit 0 "$TOML" check "$DIR/good.toml"
[ -s "$DIR/stdout" ] && fail "check printed output for a valid file"
expect_output "$DIR/good.toml: ok" "$TOML" check -v "$DIR/good.toml"
expect_exit 1 "$TOML" check "$DIR/good.toml" "$DIR/duplicate.toml"
grep -q "^$DIR/duplicate.toml:3:1: key \"a\" is defined more than once\$" "$DIR/stderr" ||
	fail "check: unexpected message: $(cat "$DIR/stderr")"
expect_exit 1 "$TOML" check "$DIR/escape.toml"
grep -q "escape.toml:1:6: invalid escape sequence" "$DIR/stderr" || fail "check: escape position"
expect_exit 2 "$TOML" check "$DIR/missing.toml"
expect_exit 2 "$TOML" check "$DIR/missing.toml" "$DIR/duplicate.toml"
expect_exit 0 "$TOML" check docs/pypi-server.example.toml

# get
expect_output "demo" "$TOML" get "$DIR/good.toml" title
expect_output "8080" "$TOML" get "$DIR/good.toml" server.port
expect_output "b" "$TOML" get "$DIR/good.toml" 'server.hosts[1]'
expect_output "bob" "$TOML" get "$DIR/good.toml" 'users[1].name'
expect_output "[1, 2]" "$TOML" get "$DIR/good.toml" '"spaced key"'
expect_output "0.1" "$TOML" get "$DIR/good.toml" ratio
expect_output "1979-05-27T07:32:00Z" "$TOML" get "$DIR/good.toml" when
expect_output '{ name = "Tom" }' "$TOML" get "$DIR/good.toml" owner
expect_exit 1 "$TOML" get "$DIR/good.toml" server.missing
expect_exit 1 "$TOML" get "$DIR/good.toml" 'users[5]'
expect_exit 2 "$TOML" get "$DIR/good.toml"

# type and keys
expect_output "integer" "$TOML" type "$DIR/good.toml" server.port
expect_output "datetime" "$TOML" type "$DIR/good.toml" when
expect_output "table" "$TOML" type "$DIR/good.toml"
expect_output "port
hosts" "$TOML" keys "$DIR/good.toml" server
expect_output "[0]
[1]" "$TOML" keys "$DIR/good.toml" users
expect_exit 1 "$TOML" keys "$DIR/good.toml" title

# standard input
expect_output "42" sh -c "printf 'n = 42\n' | \"$TOML\" get - n"

# floats too large for a double are +/-inf, as in Python
printf 'big = 1e400\nneg = -1e400\n' > "$DIR/overflow.toml"
expect_output "inf" "$TOML" get "$DIR/overflow.toml" big
expect_output "-inf" "$TOML" get "$DIR/overflow.toml" neg
expect_output '{"type": "float", "value": "-inf"}' "$TOML" json -t "$DIR/overflow.toml" neg

# json
expect_output '{"type": "integer", "value": "8080"}' "$TOML" json -t "$DIR/good.toml" server.port
expect_output '"alice"' "$TOML" json "$DIR/good.toml" 'users[0].name'
expect_output '"1979-05-27T07:32:00Z"' "$TOML" json "$DIR/good.toml" when

# decode (toml-test): one line of tagged JSON, or exit 1 with the error
expect_output '{"a":{"type":"integer","value":"1"}}' sh -c "printf 'a = 1\n' | \"$TOML\" decode"
expect_exit 1 sh -c "\"$TOML\" decode < \"$DIR/duplicate.toml\""

# flat: every line is PATH = VALUE, and PATH works with get
"$TOML" flat "$DIR/good.toml" > "$DIR/flat"
grep -q '^server.hosts\[1\] = "b"$' "$DIR/flat" || fail "flat: server.hosts[1]"
grep -q '^"spaced key"\[0\] = 1$' "$DIR/flat" || fail "flat: quoted key"
expect_output "alice" "$TOML" get "$DIR/good.toml" "$(sed -n 's/^\(users\[0\][^ ]*\) = .*/\1/p' "$DIR/flat")"

# fmt: the output is TOML that describes the same data
"$TOML" fmt "$DIR/good.toml" > "$DIR/formatted.toml"
"$TOML" check "$DIR/formatted.toml" || fail "fmt output is not valid TOML"
"$TOML" flat "$DIR/formatted.toml" | sort > "$DIR/flat2"
sort "$DIR/flat" > "$DIR/flat1"
cmp -s "$DIR/flat1" "$DIR/flat2" || fail "fmt changed the data"
grep -q '^\[\[users\]\]$' "$DIR/formatted.toml" || fail "fmt: array of tables"

# usage errors
expect_exit 2 "$TOML"
expect_exit 2 "$TOML" frobnicate
expect_exit 2 "$TOML" decode extra-argument
expect_exit 0 "$TOML" help
expect_exit 0 "$TOML" version
grep -q "TOML 1.1.0" "$DIR/stdout" || fail "version"

if [ "$FAILED" -ne 0 ]; then
	exit 1
fi
echo "toml_cli_smoke: all checks passed"
