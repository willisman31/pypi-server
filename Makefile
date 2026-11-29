# pypi-server - build file (POSIX make; GNU make and BSD make both work).
#
#   make                build bin/pypi_server, bin/pypi_admin, bin/pypi_toml
#   make test           unit tests and the CLI smoke tests
#   make check          test + every C standard + gcc and clang + C++ headers
#   make toml-test      TOML v1.1 compliance suite (see toml-parser/README)
#   make install        install the programs into $(PREFIX)/bin
#   make clean
#
# Development builds treat warnings as errors. For a release build that
# tolerates warnings from newer compilers:   make WERROR=
#
# No make at all? Every program builds with a single compiler call:
#   cc -o pypi_admin cmd/pypi_admin.c src/*.c toml-parser/toml.c
#   cc -o pypi_toml toml-parser/toml_cli.c toml-parser/toml.c

.POSIX:
.SUFFIXES:
.SUFFIXES: .c .o

CC = cc
CXX = c++
STD = -std=c89 -pedantic
WARN = -Wall -Wextra -Wshadow -Wstrict-prototypes -Wmissing-prototypes \
	-Wpointer-arith -Wcast-qual -Wwrite-strings -Wvla \
	-Wdeclaration-after-statement
WERROR = -Werror
OPT = -O2 -g
CFLAGS = $(STD) $(WARN) $(WERROR) $(OPT)
LDFLAGS =
AR = ar
PREFIX = /usr/local

PS_OBJ = src/ps_base.o src/ps_str.o src/ps_log.o src/ps_name.o \
	src/ps_dist.o src/ps_sha256.o src/ps_escape.o src/ps_os.o \
	src/ps_repo.o src/ps_index.o src/ps_config.o src/ps_http.o \
	src/ps_httpd.o
TOML_OBJ = toml-parser/toml.o
CMD_OBJ = cmd/pypi_server.o cmd/pypi_admin.o toml-parser/toml_cli.o
TEST_OBJ = tests/test_main.o tests/test_str.o tests/test_name.o \
	tests/test_dist.o tests/test_sha256.o tests/test_escape.o \
	tests/test_index.o tests/test_toml.o

HEADERS = src/ps_base.h src/ps_str.h src/ps_log.h src/ps_name.h \
	src/ps_dist.h src/ps_sha256.h src/ps_escape.h src/ps_os.h \
	src/ps_repo.h src/ps_index.h src/ps_config.h src/ps_http.h \
	src/ps_httpd.h toml-parser/toml.h
TEST_HEADERS = tests/test.h

ALL_SRC = src/ps_base.c src/ps_str.c src/ps_log.c src/ps_name.c \
	src/ps_dist.c src/ps_sha256.c src/ps_escape.c src/ps_os.c \
	src/ps_repo.c src/ps_index.c src/ps_config.c src/ps_http.c \
	src/ps_httpd.c toml-parser/toml.c cmd/pypi_server.c \
	cmd/pypi_admin.c toml-parser/toml_cli.c tests/test_main.c \
	tests/test_str.c tests/test_name.c tests/test_dist.c \
	tests/test_sha256.c tests/test_escape.c tests/test_index.c \
	tests/test_toml.c tests/check_headers.c

LIB_PS = lib/libpypiserver.a
LIB_TOML = lib/libtoml.a
PROGRAMS = bin/pypi_server bin/pypi_admin bin/pypi_toml

all: $(PROGRAMS)

$(LIB_PS): $(PS_OBJ)
	@mkdir -p lib
	rm -f $@
	$(AR) -rcs $@ $(PS_OBJ)

$(LIB_TOML): $(TOML_OBJ)
	@mkdir -p lib
	rm -f $@
	$(AR) -rcs $@ $(TOML_OBJ)

bin/pypi_server: cmd/pypi_server.o $(LIB_PS) $(LIB_TOML)
	@mkdir -p bin
	$(CC) $(LDFLAGS) -o $@ cmd/pypi_server.o $(LIB_PS) $(LIB_TOML)

bin/pypi_admin: cmd/pypi_admin.o $(LIB_PS) $(LIB_TOML)
	@mkdir -p bin
	$(CC) $(LDFLAGS) -o $@ cmd/pypi_admin.o $(LIB_PS) $(LIB_TOML)

bin/pypi_toml: toml-parser/toml_cli.o $(LIB_TOML)
	@mkdir -p bin
	$(CC) $(LDFLAGS) -o $@ toml-parser/toml_cli.o $(LIB_TOML)

tests/run-tests: $(TEST_OBJ) $(LIB_PS) $(LIB_TOML)
	$(CC) $(LDFLAGS) -o $@ $(TEST_OBJ) $(LIB_PS) $(LIB_TOML)

# Every object is rebuilt when any header changes: crude, but always right.
$(PS_OBJ) $(TOML_OBJ) $(CMD_OBJ) $(TEST_OBJ): $(HEADERS) $(TEST_HEADERS)

.c.o:
	$(CC) $(CFLAGS) -c -o $@ $<

test: tests/run-tests bin/pypi_admin bin/pypi_toml
	tests/run-tests
	sh tests/cli_smoke.sh bin/pypi_admin
	sh tests/toml_cli_smoke.sh bin/pypi_toml

# TOML compliance (https://github.com/toml-lang/toml-test). With the Go
# program toml-test installed:   make toml-test
# With only a checkout of the toml-test repository and Python 3:
#   make toml-test TOML_TEST_DIR=/path/to/toml-test
TOML_TEST_DIR =
toml-test: bin/pypi_toml
	@if [ -n "$(TOML_TEST_DIR)" ]; then \
		python3 -I toml-parser/test/run_toml_test.py "$(TOML_TEST_DIR)/tests" 1.1.0 bin/pypi_toml decode; \
	else \
		toml-test test -toml=1.1 -decoder='bin/pypi_toml decode'; \
	fi

# The checks below drive gcc/clang-style compilers (-fsyntax-only, -x).
check: test check-std check-cc check-headers

# Dependable C code must compile unchanged under every C standard.
check-std:
	@for std in c89 c99 c11 c17 c23; do \
		echo "$(CC) -std=$$std"; \
		$(CC) -std=$$std -pedantic $(WARN) $(WERROR) -fsyntax-only $(ALL_SRC) || exit 1; \
	done

check-cc:
	@for cc in gcc clang; do \
		if command -v $$cc >/dev/null 2>&1; then \
			echo "$$cc $(STD)"; \
			$$cc $(STD) $(WARN) $(WERROR) -fsyntax-only $(ALL_SRC) || exit 1; \
		fi; \
	done

check-headers:
	@for header in $(HEADERS); do \
		printf '#include "%s"\n' "$$header" | \
			$(CC) $(STD) $(WARN) $(WERROR) -fsyntax-only -x c - || exit 1; \
	done
	@echo "headers compile standalone"
	$(CXX) -x c++ -std=c++98 -pedantic -Wall -Wextra $(WERROR) -fsyntax-only tests/check_headers.c

install: $(PROGRAMS)
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	cp bin/pypi_server bin/pypi_admin bin/pypi_toml $(DESTDIR)$(PREFIX)/bin/

clean:
	rm -f $(PS_OBJ) $(TOML_OBJ) $(CMD_OBJ) $(TEST_OBJ) tests/run-tests
	rm -rf bin lib

.PHONY: all test toml-test check check-std check-cc check-headers install clean
