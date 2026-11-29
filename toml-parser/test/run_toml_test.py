"""Minimal stand-in for the toml-test runner (github.com/toml-lang/toml-test),
for machines without Go. It needs only a checkout of that repository:

    python3 -I run_toml_test.py TOML_TEST/tests 1.1.0 bin/pypi_toml decode

Usage: python3 -I run_toml_test.py TESTS_DIR VERSION DECODER [ARGS...]

Runs every test listed in TESTS_DIR/files-toml-VERSION against DECODER,
using the same rules as toml-test's json.go:
  - invalid tests: the decoder must exit 1 and write to stderr
  - valid tests: stdout must be tagged JSON equal to the .json file; floats
    compare numerically (nan == nan, sign ignored for nan), date-times compare
    as instants after normalizing ' '/'t'/'z', bools compare case-insensitive.
"""
import calendar
import json
import re
import subprocess
import sys

DT = re.compile(
    r"^(?:(\d{4})-(\d{2})-(\d{2}))?"
    r"(?:T?(\d{2}):(\d{2}):(\d{2})(?:\.(\d+))?)?"
    r"(Z|[+-]\d{2}:\d{2})?$"
)


def parse_dt(kind, text):
    text = text.replace(" ", "T").replace("t", "T").replace("z", "Z")
    m = DT.match(text)
    if not m:
        raise ValueError(text)
    y, mo, d, h, mi, s, frac, off = m.groups()
    ns = int((frac or "0")[:9].ljust(9, "0"))
    if kind == "datetime":
        if off is None:
            raise ValueError("no offset: " + text)
        offset = 0 if off == "Z" else (1 if off[0] == "+" else -1) * (int(off[1:3]) * 60 + int(off[4:6]))
        secs = calendar.timegm((int(y), int(mo), int(d), int(h), int(mi), int(s), 0, 0, 0)) - offset * 60
        return (secs, ns)
    if off is not None:
        raise ValueError("unexpected offset: " + text)
    return (y, mo, d, h, mi, s, ns)


def is_value(m):
    return isinstance(m, dict) and len(m) == 2 and "type" in m and "value" in m


def cmp(want, have, key):
    if isinstance(want, list):
        if not isinstance(have, list):
            return "%s: expected array, got %r" % (key, have)
        if len(want) != len(have):
            return "%s: array length %d != %d" % (key, len(want), len(have))
        for i, (w, h) in enumerate(zip(want, have)):
            r = cmp(w, h, "%s[%d]" % (key, i))
            if r:
                return r
        return None
    if not isinstance(have, dict):
        return "%s: expected table/value, got %r" % (key, have)
    if is_value(want) != is_value(have):
        return "%s: value/table mismatch: want %r have %r" % (key, want, have)
    if is_value(want):
        wt, ht = want["type"], have["type"]
        if wt != ht:
            return "%s: type %s != %s" % (key, wt, ht)
        wv, hv = want["value"], have["value"]
        if not isinstance(hv, str):
            return "%s: value is not a string: %r" % (key, hv)
        if wt == "float":
            wv, hv = wv.lower(), hv.lower()
            if wv.endswith("nan") or hv.endswith("nan"):
                return None if wv.lstrip("+-") == hv.lstrip("+-") else "%s: %s != %s" % (key, wv, hv)
            try:
                hf = float(hv)
            except ValueError:
                return "%s: not a float: %r" % (key, hv)
            if float(wv) != hf:
                return "%s: %r != %r" % (key, wv, hv)
            return None
        if wt in ("datetime", "datetime-local", "date-local", "time-local"):
            try:
                hd = parse_dt(wt, hv)
            except ValueError as e:
                return "%s: bad datetime %r (%s)" % (key, hv, e)
            if parse_dt(wt, wv) != hd:
                return "%s: %s != %s" % (key, wv, hv)
            return None
        if wt == "bool":
            wv, hv = wv.lower(), hv.lower()
        return None if wv == hv else "%s: %r != %r" % (key, wv, hv)
    for k in want:
        if k not in have:
            return "%s: missing key %r" % (key, k)
    for k in have:
        if k not in want:
            return "%s: unexpected key %r" % (key, k)
    for k in want:
        r = cmp(want[k], have[k], key + "." + k if key else k)
        if r:
            return r
    return None


def main():
    tests_dir, version, decoder = sys.argv[1], sys.argv[2], sys.argv[3:]
    with open("%s/files-toml-%s" % (tests_dir, version)) as f:
        names = [line.strip() for line in f if line.strip().endswith(".toml")]
    passed = failed = 0
    for name in names:
        with open("%s/%s" % (tests_dir, name), "rb") as f:
            data = f.read()
        try:
            proc = subprocess.run(decoder, input=data, capture_output=True, timeout=10)
        except subprocess.TimeoutExpired:
            print("FAIL %s: timeout" % name)
            failed += 1
            continue
        problem = None
        if name.startswith("invalid/"):
            if proc.returncode != 1 or not proc.stderr:
                problem = "expected an error, got exit %d: %s" % (proc.returncode, proc.stdout[:200])
        else:
            if proc.returncode != 0 or proc.stderr:
                problem = "exit %d: %s" % (proc.returncode, proc.stderr.decode("utf-8", "replace").strip())
            else:
                with open("%s/%s.json" % (tests_dir, name[:-5]), "rb") as f:
                    want = json.loads(f.read())
                try:
                    have = json.loads(proc.stdout)
                except ValueError as e:
                    problem = "bad JSON output: %s" % e
                else:
                    problem = cmp(want, have, "")
        if problem:
            failed += 1
            print("FAIL %s: %s" % (name, problem))
        else:
            passed += 1
    print("toml-test %s: %d passed, %d failed" % (version, passed, failed))
    sys.exit(1 if failed else 0)


main()
