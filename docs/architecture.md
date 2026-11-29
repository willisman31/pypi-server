# Architecture

## Goals that shape the design

1. **No dependencies** beyond the C standard library and POSIX.
2. **Dependable C**: code that compiles unchanged with any C compiler under
   any C standard (docs/dependable-c.md).
3. **Modular**: everything the server can do is a library function, so CLI
   tools that test, inspect or drive the server during deployment are short
   programs over the same code, not reimplementations.
4. **Static first**: the index is a tree of files that is regenerated when
   the repository changes. Serving it is plain file I/O, and any web server
   can serve it while pypi-server's HTTP layer is unfinished.

## Modules

Each module is one `src/ps_<name>.c` with a header of the same name. The
`ps_` prefix marks every external identifier.

| Module      | Responsibility                                         | Uses                       |
|-------------|--------------------------------------------------------|----------------------------|
| ps_base     | integer types, limits, PsStatus codes                  | -                          |
| ps_str      | PsBuf (growable buffer), PsStrList, ASCII, paths       | base                       |
| ps_log      | leveled logging to stderr                              | base                       |
| ps_name     | project name validation and normalization              | str                        |
| ps_dist     | wheel / sdist file name parsing, safe file names       | name, str                  |
| ps_sha256   | SHA-256, hex encoding, file hashing                    | base                       |
| ps_escape   | HTML, JSON, URL escaping; URL decoding                 | str                        |
| ps_os       | **POSIX layer**: stat, list, mkdir, atomic write, move | str                        |
| ps_repo     | repository model; scan packages/; arrange files        | dist, name, os, sha256, log|
| ps_index    | Simple API pages (HTML + JSON); write simple/ tree     | repo, escape, os           |
| ps_config   | PsConfig: defaults, TOML file, describe as TOML        | os, index, **toml**        |
| ps_http     | HTTP/1.1 message parsing and formatting, no sockets    | str                        |
| ps_httpd    | server loop and routing (stub)                         | config, http, (net)        |
| toml        | `toml-parser/`: standalone TOML v1.1.0 library         | C library only             |

Rules:

- Only `ps_os` (and the future `ps_net`) may include POSIX headers. A port
  to another OS means replacing those two files.
- `ps_http` does no I/O, so the server, a test client and unit tests can all
  use it with in-memory buffers.
- `toml-parser/` knows nothing about `src/`. It can be copied into another
  project as is.
- Programs in `cmd/` contain argument parsing and output formatting only.

## On-disk layout

    <data root>/
        incoming/                          uploads land here (hidden while partial)
        packages/<project>/<file>          stored distributions
        packages/<project>/<file>.metadata PEP 658 core metadata (optional)
        packages/<project>/project.toml    reserved: status, yanks (planned)
        simple/index.html  index.json      project list
        simple/<project>/index.html  index.json

`<project>` is always the normalized name. Every page in `simple/` is
written to a hidden temporary file and renamed into place, so a reader
(the server, nginx, rsync) never sees a half-written page. Project pages are
written before the root page that links to them. Distribution files are
moved with link()+unlink(), which fails instead of replacing an existing
file. PyPI also refuses to accept the same file name twice.

Because of those two properties, `pypi_admin arrange` and `pypi_admin index`
are safe to run while the server is live, for example from a deployment
script or a cron job.

## URL layout (served by ps_httpd once written)

| Method | Path                           | Response                              |
|--------|--------------------------------|---------------------------------------|
| GET    | `/simple/`                     | `simple/index.{html,json}` by Accept  |
| GET    | `/simple/<project>/`           | `simple/<project>/index.{html,json}`  |
| GET    | `/simple/<name>` (no slash, or unnormalized) | 301 to the normalized URL with `/` |
| GET    | `/packages/<project>/<file>`   | file bytes (also `.metadata`)         |
| POST   | `/legacy/`                     | twine-compatible upload               |
| GET    | `/_health`                     | `200 ok`, for load balancers and deploy checks |

Content negotiation follows the spec digest in docs/requirements.md: the
server picks JSON or HTML from `Accept` (and the optional `?format=`), sends
the matching `Content-Type`, and answers 406 when nothing acceptable exists.
Errors use RFC 9457 `application/problem+json` (PEP 847).

## Upload path (planned)

1. `ps_httpd` streams the `multipart/form-data` body (RFC 7578) into a hidden
   file in `incoming/` without buffering it in memory, hashing it on the way.
2. It checks Basic auth, the `:action`/`protocol_version` fields, the file
   name (`ps_dist_is_safe_filename`, `ps_dist_parse_filename`), that `name`
   normalizes to the file's project, the size limit, and `sha256_digest`.
3. The file is renamed to its real name in `incoming/`, then
   `ps_repo_arrange()` moves it into `packages/` and the project page and
   root page are regenerated.

## Tools for testing and deployment

Existing:

- `pypi_admin`: init, arrange, index, list, config, normalize, inspect, hash
- `pypi_server --check-config`: validate and print the effective config
- `pypi_toml`: validate, query and convert any TOML file (check, get, type, keys,
  json, flat, fmt), and the toml-test decoder (`pypi_toml decode`)

Planned (each a small `cmd/*.c` over the library):

- `pypi-probe`: HTTP client built on ps_http + ps_net. Checks a running
  server: health, negotiation (HTML vs JSON vs 406), redirects, hash
  integrity of every listed file, and test uploads.
- A control channel: a UNIX domain socket in the data root speaking a
  line protocol (`status`, `reindex`, `reload`, `stop`), so deployment
  scripts can trigger reindexing or a config reload without signals.
  `pypi_admin` would get matching `ctl` subcommands.

## Roadmap

1. ~~TOML parser and config loading~~ (done; see toml-parser/README).
2. `ps_http` request parser + `ps_net` + a single-threaded `ps_httpd` serving
   `simple/` and `packages/` with content negotiation.
3. Uploads: multipart parser, Basic auth (users in the TOML config, password
   hashes via a from-scratch PBKDF2-HMAC-SHA256), digest verification.
4. Core metadata: a zip reader + inflate (RFC 1951) to pull `METADATA` out
   of wheels and write the `.metadata` file; gzip + tar for sdist
   `PKG-INFO`. That also gives `Requires-Python` for the index.
5. PEP 440 version module: canonical version check, sorting.
6. `project.toml` per project: status markers (PEP 792), yanks (PEP 592).
7. Hash cache, so `index` does not rehash every file on every run; pruning
   of `simple/<project>/` pages for projects removed from `packages/`.
8. Concurrency: worker threads (POSIX threads, as Dependable C recommends)
   or pre-forked processes; ps_log and ps_os temp names then need locks.
