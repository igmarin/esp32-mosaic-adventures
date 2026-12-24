# Rules for the C unit tests, shared by every app. An app's tests/Makefile sets these, then
# includes this file:
#   MODULE_SRCS       plain C sources, linked into every test
#   MODULE_INCLUDES   -I flags of their headers
#   CONTROLLER_TESTS  optional: tests of a screen controller, which calls GSP
#   CONTROLLER_SRCS   optional: sources linked into CONTROLLER_TESTS only
#   COVERAGE_MIN      minimum line coverage of MODULE_SRCS and CONTROLLER_SRCS together, in
#                     percent. It only goes up: raise it when coverage rises, never lower it
#                     to make a change pass.
# Only CONTROLLER_TESTS see the fake headers: the app's own in stubs/ and the shared ones in
# tests/c/stubs/.
# An app's own rules go after the include, where BUILD and COV_BUILD are defined.
#
# Each test_*.c in the app's tests/ is built, linked and run; any failure fails make.
# Builds with clang or gcc, chosen by CC from the command line or the environment (make's default is cc):
#   make -C projects/<app>/tests CC=gcc
# Line coverage, with clang: make -C projects/<app>/tests coverage

# This file's folder, tests/. Read before anything else is included.
TESTS_DIR := $(dir $(lastword $(MAKEFILE_LIST)))
SHARED_STUBS := $(TESTS_DIR)c/stubs

# A sanitizer report ends the test (-fno-sanitize-recover); without it UBSan prints and goes on.
CFLAGS := -std=c11 -Wall -Wextra -Werror -Wshadow -Wconversion -Wstrict-prototypes -Wmissing-prototypes \
	-Wundef -Wformat=2 -Wvla -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -g
# -Wdocumentation (Doxygen checks) exists only in clang.
ifneq ($(findstring clang,$(shell $(CC) --version 2>/dev/null)),)
CFLAGS += -Wdocumentation
endif
LDLIBS := -lm

# One folder per compiler name (the last word of CC), so make test with gcc does not reuse clang's binaries.
BUILD := build/$(notdir $(lastword $(CC)))
TESTS := $(patsubst %.c,%,$(wildcard test_*.c))
# Every test is rebuilt when a header or these rules change.
DEPS := $(wildcard *.h stubs/*.h $(SHARED_STUBS)/*.h) $(shell find ../components -name '*.h') $(MAKEFILE_LIST)

# Coverage uses clang source-based coverage. COV_CC, LLVM_PROFDATA and LLVM_COV must
# come from the same LLVM release. On macOS, Apple clang pairs with Xcode's tools.
# Not CC: coverage needs clang even when the plain tests build with gcc.
COV_CC ?= clang
ifneq ($(shell command -v xcrun 2>/dev/null),)
LLVM_PROFDATA ?= xcrun llvm-profdata
LLVM_COV ?= xcrun llvm-cov
else
LLVM_PROFDATA ?= llvm-profdata
LLVM_COV ?= llvm-cov
endif
COV_CFLAGS := -std=c11 -Wall -Wextra -Werror -g -O0 -fprofile-instr-generate -fcoverage-mapping
COV_BUILD := build/coverage
COV_BINS := $(addprefix $(COV_BUILD)/,$(TESTS))
# llvm-cov takes the first binary as is and the others after -object.
COV_OBJECTS := $(firstword $(COV_BINS)) $(addprefix -object ,$(wordlist 2,$(words $(COV_BINS)),$(COV_BINS)))
COV_PROFILE := $(COV_BUILD)/tests.profdata
COV_SUMMARY := $(COV_BUILD)/summary.json

.PHONY: all clean coverage
all:
ifeq ($(TESTS),)
	@echo "no tests"
else
	@for t in $(TESTS); do $(MAKE) --no-print-directory run-$$t || exit 1; done
endif

run-%: $(BUILD)/%
	./$<

CONTROLLER_BINS := $(addprefix $(BUILD)/,$(CONTROLLER_TESTS)) $(addprefix $(COV_BUILD)/,$(CONTROLLER_TESTS))
$(CONTROLLER_BINS): EXTRA_SRCS := $(CONTROLLER_SRCS)
$(CONTROLLER_BINS): EXTRA_INCLUDES := -Istubs -I$(SHARED_STUBS)
$(CONTROLLER_BINS): $(CONTROLLER_SRCS)

$(BUILD)/%: %.c $(MODULE_SRCS) $(DEPS) | $(BUILD)
	$(CC) $(CFLAGS) -I. $(MODULE_INCLUDES) $(EXTRA_INCLUDES) $< $(MODULE_SRCS) $(EXTRA_SRCS) -o $@ $(LDLIBS)

$(BUILD) $(COV_BUILD):
	mkdir -p $@

# Runs every test with coverage, prints the report for MODULE_SRCS and CONTROLLER_SRCS only
# (test files are left out). Fails if one of those sources is in no test binary, which llvm-cov
# leaves out of the report without a message, or if line coverage is below COVERAGE_MIN.
coverage: $(COV_BINS)
ifeq ($(TESTS),)
	$(error no test_*.c files: nothing to measure)
endif
	rm -f $(COV_BUILD)/*.profraw
	@for t in $(COV_BINS); do LLVM_PROFILE_FILE=$$t.profraw ./$$t || exit 1; done
	$(LLVM_PROFDATA) merge -sparse $(COV_BUILD)/*.profraw -o $(COV_PROFILE)
	$(LLVM_COV) report $(COV_OBJECTS) -instr-profile=$(COV_PROFILE) $(MODULE_SRCS) $(CONTROLLER_SRCS)
	@# Export to a file first, so a failing export stops make with its own error.
	$(LLVM_COV) export -summary-only $(COV_OBJECTS) -instr-profile=$(COV_PROFILE) $(MODULE_SRCS) $(CONTROLLER_SRCS) \
		> $(COV_SUMMARY)
	@python3 -c 'import json, os, sys; data = json.load(open(sys.argv[1]))["data"][0]; \
		seen = {os.path.realpath(f["filename"]) for f in data["files"]}; \
		lost = [s for s in sys.argv[3:] if os.path.realpath(s) not in seen]; \
		lost and sys.exit("No coverage data, is each in a test binary? " + " ".join(lost)); \
		p = data["totals"]["lines"]["percent"]; m = float(sys.argv[2]); \
		print(f"Line coverage {p:.2f}%, minimum {m:g}%"); \
		sys.exit(0 if p >= m else "Line coverage is below COVERAGE_MIN")' \
		$(COV_SUMMARY) $(COVERAGE_MIN) $(MODULE_SRCS) $(CONTROLLER_SRCS)

$(COV_BUILD)/%: %.c $(MODULE_SRCS) $(DEPS) | $(COV_BUILD)
	$(COV_CC) $(COV_CFLAGS) -I. $(MODULE_INCLUDES) $(EXTRA_INCLUDES) $< $(MODULE_SRCS) $(EXTRA_SRCS) -o $@ $(LDLIBS)

clean:
	rm -rf build
