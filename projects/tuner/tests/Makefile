# Unit tests for the plain C modules. Build with: make -C projects/tuner/tests
# Each test_*.c is linked against MODULE_SRCS and run; any failure fails make.

CC := cc
CFLAGS := -std=c11 -Wall -Wextra -Wdocumentation -Werror -fsanitize=address,undefined -g
LDLIBS := -lm

# Module sources and include directories under test. Later tasks extend these.
MODULE_SRCS := ../components/app_pitch/app_pitch.c ../components/app_tuner/tuner_model.c
MODULE_INCLUDES := -I../components/app_pitch/include -I../components/app_tuner/include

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

$(BUILD)/%: %.c $(MODULE_SRCS) $(wildcard *.h) | $(BUILD)
	$(CC) $(CFLAGS) -I. $(MODULE_INCLUDES) $< $(MODULE_SRCS) -o $@ $(LDLIBS)

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)
