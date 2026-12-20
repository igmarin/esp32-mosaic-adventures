# Unit tests for the plain C modules. Build with: make -C projects/tuner/tests
# Each test_*.c is linked against MODULE_SRCS and run; any failure fails make.
# Builds with clang or gcc, chosen by CC from the command line or the environment (make's default is cc):
#   make -C projects/tuner/tests CC=gcc

CFLAGS := -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g
# -Wdocumentation (Doxygen checks) exists only in clang.
ifneq ($(findstring clang,$(shell $(CC) --version 2>/dev/null)),)
CFLAGS += -Wdocumentation
endif
LDLIBS := -lm

# Module sources, headers and include directories under test.
MODULE_SRCS := ../components/app_pitch/app_pitch.c ../components/app_tuner/tuner_model.c
MODULE_HEADERS := ../components/app_pitch/include/app_pitch.h ../components/app_pitch/private_include/app_pitch_peak.h \
	../components/app_tuner/include/tuner_model.h
MODULE_INCLUDES := -I../components/app_pitch/include -I../components/app_pitch/private_include \
	-I../components/app_tuner/include

BUILD := build
TESTS := $(patsubst %.c,%,$(wildcard test_*.c))

.PHONY: all clean
all:
ifeq ($(TESTS),)
	@echo "no tests"
else
	@for t in $(TESTS); do $(MAKE) --no-print-directory run-$$t || exit 1; done
endif

run-%: $(BUILD)/%
	./$<

$(BUILD)/%: %.c $(MODULE_SRCS) $(MODULE_HEADERS) $(wildcard *.h) | $(BUILD)
	$(CC) $(CFLAGS) -I. $(MODULE_INCLUDES) $< $(MODULE_SRCS) -o $@ $(LDLIBS)

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)
