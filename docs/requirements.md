# Specification digest

A working summary of what the specs require of this server, gathered from
the sources linked in README on 2026-11-28. The specs are authoritative
when they and this file disagree. "MUST/SHOULD/MAY" are the specs' words.

## Simple repository API (current version 1.4)

Version history: 1.0 PEP 629 (versioning), 1.1 PEP 700 (`versions`, `size`,
`upload-time`), 1.2 PEP 708 (`tracks`; PEP 708 has since been rejected, so
it is not implemented here), 1.3 PEP 740 (provenance), 1.4 PEP 792 (project
status). PEP 833 (Final, 2026) freezes HTML: new features target JSON, and
HTML stays at 1.4 when JSON moves on.

### URLs

- Root `/` lists projects; `/<project>/` lists files. Project URLs use the
  normalized name.
- All URLs that respond with HTML MUST end in `/`; the server SHOULD
  redirect the form without `/`. It MAY redirect unnormalized names to the
  normalized URL.
- URLs in responses may be absolute or relative.

### HTML (`application/vnd.pypi.simple.v1+html`, alias `text/html`)

- Valid HTML5. Root: one anchor per project, text = name, href = project URL.
- Project page: one anchor per file. The href MUST link to the file and the
  text MUST be the file name.
- href SHOULD carry `#<hashname>=<hexdigest>`, lowercase name; sha256
  recommended.
- `<meta name="pypi:repository-version" content="1.4">`: PEP 792 makes it
  MUST at 1.4. Clients assume 1.0 when it is missing.
- `data-requires-python`: `<` and `>` MUST be written `&lt;` / `&gt;`.
- `data-yanked`: no value or a reason string (PEP 592).
- `data-core-metadata`: `sha256=<hex>` (or `true`). PEP 714 says servers
  MUST use this name; the old `data-dist-info-metadata` MAY also be emitted
  with the same value, but servers are recommended to emit only the new one.
  **This server emits only the new name.**
- The metadata file MUST be served at `<file url>.metadata` and MUST be
  identical to the METADATA inside the distribution.
- `data-provenance` (1.3): MUST be an absolute URL with a secure origin.
- `data-gpg-sig`: `true`/`false`, and on every link if used. Not emitted:
  PyPI dropped GPG signatures.
- Project status (1.4): `<meta name="pypi:project-status" content="...">`
  SHOULD be present, and may be omitted for `active`.
  `pypi:project-status-reason` MAY be present.

### JSON (`application/vnd.pypi.simple.v1+json`)

- Every response is an object with `meta.api-version` ("1.4"). Clients
  MUST ignore unknown keys; keys starting with `_` are reserved for
  servers.
- Root: `{"meta":..., "projects":[{"name": ...}]}`.
- Project: `meta`, `name` (normalized), `versions` (1.1; a set; every file's
  version must be listed), `files`, `project-status` (1.4, optional:
  `{"status": ..., "reason": ...}`).
- File: `filename`, `url`, `hashes` (MUST be present, may be empty), `size`
  (1.1, mandatory, bytes), `requires-python`, `core-metadata` (bool or hash
  dict), `yanked` (bool or non-empty reason string), `upload-time` (1.1,
  ISO 8601 UTC `yyyy-mm-ddThh:mm:ss[.ffffff]Z`), `provenance` (1.3, URL or
  null). JSON uses only `core-metadata`, never the old `dist-info-metadata`
  key (PEP 714).

### Content negotiation (PEP 691)

- Content types: `application/vnd.pypi.simple.v1+json`, `...v1+html`,
  `text/html` (an alias for v1+html), and `application/vnd.pypi.simple.latest+json|html`
  (the server MUST answer with the concrete version's type).
- The server MUST send a `Content-Type` that matches the body.
- No `Accept` header means `*/*`. q-values are 0 to 1 with up to 3 decimals
  and default to 1. Order is not significant.
- If nothing matches, return 406, or a default type. 300 is strongly
  discouraged.
- Prefer the highest version and most expressive format; `text/html` only
  as a last resort.
- `?format=<content-type>` is optional for servers; if supported it SHOULD
  take precedence over `Accept`.

### Errors (PEP 847, Accepted 2026-11-23)

- 4xx/5xx bodies SHOULD be RFC 9457 Problem Details, and then MUST be sent
  as `application/problem+json`. Members: `type`, `title`, `status`,
  `detail`, `instance`, all optional.

### Project status markers (PEP 792)

| Status        | New uploads | Files offered          |
|---------------|-------------|------------------------|
| `active`      | allowed     | yes (default)          |
| `archived`    | MUST NOT    | yes                    |
| `quarantined` | MUST NOT    | MUST NOT (empty list)  |
| `deprecated`  | allowed     | yes; installers may warn |

### Yanking

- Yanks can be undone and redone. Mirrors MUST NOT mirror a yanked file
  without its yank marker.

## Names and file names

- Valid name, case-insensitive: `^([A-Z0-9]|[A-Z0-9][A-Z0-9._-]*[A-Z0-9])\Z`.
  `\Z`, not `$`, so a trailing newline is invalid.
- Normalize: `re.sub(r"[-_.]+", "-", name).lower()`. Compare names only
  after normalizing.
- Wheel: `{distribution}-{version}(-{build tag})?-{python tag}-{abi tag}-{platform tag}.whl`.
  The distribution part should replace runs of `-_.` with `_`, lowercased.
  Consumers must still accept `.` and uppercase. The build tag MUST start
  with a digit. The other parts contain no `-`.
- Sdist: `{name}-{version}.tar.gz`. The name is escaped like a wheel's and
  the version is canonical. Consumers MAY recognize sdists by `.tar.gz`
  plus exactly one `-`. The name and version must match PKG-INFO.
- PyPI accepts only `.whl` and `.tar.gz`. Old `.zip` sdists are recognised
  here for indexing old repositories.
- Versions: PEP 440 `[N!]N(.N)*[{a|b|rc}N][.postN][.devN]`. An index MUST
  NOT allow local versions (`+local`) on PyPI; a private index may.
  Normalization lowercases, drops leading zeros, maps alpha/beta/c/pre/preview
  to a/b/rc, rev/r to post, and ignores a leading `v`.

## Upload API (twine / legacy PyPI)

- `POST /legacy/` with `multipart/form-data`. twine authenticates with HTTP
  Basic; PyPI tokens use the user name `__token__`.
- Required fields: `:action=file_upload`, `protocol_version=1`, `content`
  (the file, with its real file name), `filetype` (`bdist_wheel` or `sdist`),
  `pyversion` (a Python tag, or `source`), `metadata_version`, `name`,
  `version`, and a digest: `sha256_digest` (hex), `md5_digest` or
  `blake2_256_digest`.
- Other core-metadata fields arrive lowercased with `-` turned into `_`,
  and repeated fields pluralized (`classifiers`). Exceptions: `platform`,
  `supported_platform`, `license_file`. `attestations` is an optional JSON
  array.
- One file per request. The first file of a version creates the release.
- Core metadata is at version 2.6 (May 2026). Only `Metadata-Version`, `Name`
  and `Version` are required. `License` and `License-Expression` are
  mutually exclusive.
- PEP 694 (Upload 2.0) is still a Draft. Not planned yet.

## TOML v1.1.0 (released 2025-12-18)

Changes since 1.0.0 that the parser must handle:

- Inline tables may span lines and may have a trailing comma.
- New escapes `\e` (U+001B) and `\xHH` (code points up to U+00FF).
- Seconds are optional in times and date-times (`14:15`); `:00` is assumed.
- Clarifications: comments never change the produced tables; dotted keys
  define tables; sub-millisecond precision is allowed; any int/float size is
  allowed (64-bit recommended, and out-of-range values MUST be an error).

Decisions for this implementation:

- A leading UTF-8 BOM is accepted and ignored. Upstream (unreleased) says
  reading one is allowed but discouraged, and writers never emit one.
- Integers are 64-bit, and overflow is a `TOML_ERROR_RANGE` error.
- Floats are C `double`. inf/nan are built without C99 macros.
- Fractional seconds are truncated, not rounded, to nanoseconds.
- Invalid dates (`2021-02-30`) are rejected.
- Nesting is limited to `TOML_MAX_DEPTH` (128), counting dotted keys and
  headers as well as arrays and inline tables.
- Out-of-range floats behave as in Python (`float()`, `tomllib`): too large
  for a double is +/-inf, too small rounds to +/-0.0.

Easy-to-miss rules: a bare CR is not a newline and is invalid even in
comments; DEL and C0 controls other than TAB are invalid in comments and
strings; `\u`/`\U` must be Unicode scalar values (no surrogates, at most
U+10FFFF); `0x`/`0o`/`0b` prefixes are lowercase only and unsigned; no
leading zeros in decimal integers, but they are allowed in exponents;
`1.`, `.1`, `1.e5` are invalid; up to two quote characters may sit directly
before a multi-line closing delimiter; `[[a]]` after `a = []` is invalid;
`[a]` after `[[a]]` is invalid; and a table defined by dotted keys cannot
be reopened with `[header]`.

Compliance: toml-test (https://github.com/toml-lang/toml-test) with
`toml-test test -toml=1.1 -decoder='bin/pypi_toml decode'` (`make toml-test`).
