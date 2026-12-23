# Unit tests for the plain C modules. Build with: make -C projects/tuner/tests
# Each test_*.c is linked against MODULE_SRCS and run; any failure fails make.
# test_app_tuner also links CONTROLLER_SRCS.
# Builds with clang or gcc, chosen by CC from the command line or the environment (make's default is cc):
#   make -C projects/tuner/tests CC=gcc
# Line coverage of MODULE_SRCS and CONTROLLER_SRCS, with clang: make -C projects/tuner/tests coverage

CFLAGS := -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g
# -Wdocumentation (Doxygen checks) exists only in clang.
ifneq ($(findstring clang,$(shell $(CC) --version 2>/dev/null)),)
CFLAGS += -Wdocumentation
endif
LDLIBS := -lm

# Module sources, headers and include directories under test.
MODULE_SRCS := ../components/app_pitch/app_pitch.c ../components/app_pitch/window_assembler.c \
	../components/app_pitch/motor_mute.c ../components/app_tuner/tuner_model.c ../components/app_tuner/tuner_screen.c
MODULE_HEADERS := ../components/app_pitch/include/app_pitch.h ../components/app_pitch/include/window_assembler.h \
	../components/app_pitch/include/motor_mute.h ../components/app_pitch/private_include/app_pitch_peak.h \
	../components/app_tuner/include/tuner_model.h ../components/app_tuner/include/tuner_screen.h
MODULE_INCLUDES := -I../components/app_pitch/include -I../components/app_pitch/private_include \
	-I../components/app_tuner/include
# The screen controller calls GSP, so only its own test links it, against the fake GSP in stubs/.
CONTROLLER_SRCS := ../components/app_tuner/app_tuner.c
CONTROLLER_HEADERS := ../components/app_tuner/include/app_tuner.h $(wildcard stubs/*.h)

BUILD := build
TESTS := $(patsubst %.c,%,$(wildcard test_*.c))

# Coverage uses clang source-based coverage. COV_CC, LLVM_PROFDATA and LLVM_COV must
# come from the same LLVM release. On macOS, Apple clang pairs with Xcode's tools.
# COVERAGE_MIN is the minimum line coverage of MODULE_SRCS and CONTROLLER_SRCS together,
# in percent. It only goes up: raise it when coverage rises, never lower it to make a change pass.
COVERAGE_MIN := 99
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
COV_BUILD := $(BUILD)/coverage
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

$(BUILD)/test_app_tuner $(COV_BUILD)/test_app_tuner: EXTRA_SRCS := $(CONTROLLER_SRCS)
$(BUILD)/test_app_tuner $(COV_BUILD)/test_app_tuner: EXTRA_INCLUDES := -Istubs
$(BUILD)/test_app_tuner $(COV_BUILD)/test_app_tuner: $(CONTROLLER_SRCS) $(CONTROLLER_HEADERS)

$(BUILD)/%: %.c $(MODULE_SRCS) $(MODULE_HEADERS) $(wildcard *.h) | $(BUILD)
	$(CC) $(CFLAGS) -I. $(MODULE_INCLUDES) $(EXTRA_INCLUDES) $< $(MODULE_SRCS) $(EXTRA_SRCS) -o $@ $(LDLIBS)

$(BUILD) $(COV_BUILD):
	mkdir -p $@

# Runs every test with coverage, prints the report for MODULE_SRCS and CONTROLLER_SRCS only
# (test files are left out) and fails if line coverage is below COVERAGE_MIN.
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
	@python3 -c 'import json, sys; p = json.load(open(sys.argv[1]))["data"][0]["totals"]["lines"]["percent"]; \
		m = float(sys.argv[2]); print(f"Line coverage {p:.2f}%, minimum {m:g}%"); \
		sys.exit(0 if p >= m else "Line coverage is below COVERAGE_MIN")' $(COV_SUMMARY) $(COVERAGE_MIN)

$(COV_BUILD)/%: %.c $(MODULE_SRCS) $(MODULE_HEADERS) $(wildcard *.h) | $(COV_BUILD)
	$(COV_CC) $(COV_CFLAGS) -I. $(MODULE_INCLUDES) $(EXTRA_INCLUDES) $< $(MODULE_SRCS) $(EXTRA_SRCS) -o $@ $(LDLIBS)

clean:
	rm -rf $(BUILD)
