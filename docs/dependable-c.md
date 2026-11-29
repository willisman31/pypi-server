# Dependable C in this project

Source: https://dependablec.org (Eskil Steenberg). The site describes "a
subset of C for developers who want to write Dependable C": the plainest
possible C, which works in every version of the standard and needs no
extensions, special compiler settings or build steps. It prioritises
compatibility, where MISRA prioritises safety. It deliberately does not
prescribe formatting, so the layout conventions at the end are this
project's own.

`make check` enforces what a compiler can: `-std=c89 -pedantic -Werror` plus
compilation under C99, C11, C17 and C23, with both gcc and clang, and every
header as C++98.

## Language

- **C89 subset that also compiles as every later standard.** No C99 or
  later features (`//` comments, `bool`, `inline`, `long long`, `snprintf`,
  designated initializers, compound literals, flexible array members,
  `restrict`).
- **Declarations at the beginning of a scope**, never mixed with statements,
  never in a `for (...)` header.
- **No VLAs.** Large buffers have fixed, named sizes (`PS_PATH_MAX`) or are
  heap allocated.
- **No recursion without a tested hard limit.** The TOML parser, its free
  routine and the `pypi_toml` CLI's writers recurse, bounded by `TOML_MAX_DEPTH`:
  no value is ever created deeper than that (tests/test_toml.c checks the
  limit). Nothing else recurses.
- **No identifiers that later standards or C++ reserve**: `true`, `false`,
  `bool`, `inline`, `new`, `delete`, `class`, `this`, `template`, `typeof`,
  and so on. Nothing starts with an underscore.
- Booleans are `int` with `TRUE` / `FALSE` (defined in ps_base.h).
- C89 only guarantees string literals of 509 characters (after
  concatenation). Long output is written in several pieces.

## Initialization

- No brace initialization of structs (`= {0}`, `= {}`): every member is
  assigned explicitly, usually in a `ps_*_init()` function.
- No `memset`/`calloc` to initialize structs or pointers (all-bits-zero is
  not guaranteed to be a null pointer).
- Strings start empty with `s[0] = '\0'`, not by clearing the whole array.
- Never read an uninitialized value.
- Exception: `static const` lookup tables of plain values (the SHA-256
  round constants) use brace initializers. This is fully specified C89, and
  it is the only way to write a constant table.

## Integers

- Assumptions the site calls fair: `char` is 8 bits, `int` is at least 32
  bits, ASCII source.
- 64-bit values use `ps_i64` / `ps_u64` (and `toml_int64`): `long` on LP64,
  otherwise a type the builder names with `-DPS_INT64=...`. There is no
  `long long` in the code itself.
- Code that needs exactly 32 bits (SHA-256) masks with `0xFFFFFFFF` after
  every operation, so it is also right where `int` is wider.
- Signed overflow is undefined. Sizes are checked before they are added,
  for example in `ps_buf_reserve`.
- `sizeof` is not applied to arrays; buffer sizes are named constants.

## Pointers and memory

- `malloc`, `realloc`, `free` only. No platform allocators.
- Ownership is explicit: every `*_init` has a matching `*_free`.
- Pointers are never converted to integers and never compared across objects.
- Arrays are grown through a `void *` local. Casting `PsProject **` to
  `void **` is not portable.
- Strings are terminated with `'\0'`, never `0` or `NULL`.
- No type punning through casts.

## Library and platform

- Standard library only, and selectively: `<string.h>` memory/string
  functions, `<stdio.h>` streams, `<stdlib.h>` allocation and `qsort`,
  `<time.h>`. No `<ctype.h>`, whose results depend on the locale; ps_str
  has ASCII helpers. No `snprintf` (C99); text is built with PsBuf.
- **Platform code is wrapped.** Only `ps_os.c` (and later `ps_net.c`)
  include POSIX headers. Those files define `_POSIX_C_SOURCE 200809L` as
  their first line. That macro starts with an underscore, but it is the
  feature-test macro POSIX documents for applications to define.
- Threads, when they arrive, are POSIX threads behind a wrapper.
  Dependable C rates them above C11 threads.

## Errors

- Functions that can fail return `PsStatus`.
- `PsBuf` errors are sticky: after a failed allocation, later appends do
  nothing. Callers check `ps_buf_status()` once at the end.
- Programs exit with 0 (ok), 1 (failure) or 2 (usage error).

## Headers

- No function bodies in headers. Every header has `extern "C"` guards and
  compiles as C++.
- Each header includes what it needs and compiles on its own.

## Conventions (this project's choice)

- Prefix `ps_` on functions, `Ps` on types, `PS_` on macros and enum
  constants. The TOML library uses `toml_` / `Toml` / `TOML_`.
- Module = one `.c` and one `.h`, named after the prefix.
- Tabs for indentation, braces on their own lines, `if(x)` without a space,
  `/* */` comments.
