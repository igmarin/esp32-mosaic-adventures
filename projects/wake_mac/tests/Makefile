# Unit tests for the plain C modules. Build with: make -C projects/wake_mac/tests
# tests/unit.mk at the repository root has the rules and says what each variable is.

# Sources under test: every .c file under ../components, subfolders too, except these, which need
# ESP-IDF or GSP and are not linked into every test. platform_pc.c is the simulator's backend.
# A new module is measured without being listed here.
MODULE_SRCS := $(filter-out %/app_display.c %/app_presence.c %/app_wake.c %/platform_pc.c,\
	$(sort $(shell find ../components -name '*.c')))
MODULE_INCLUDES := -I../components/app_presence/include -I../components/app_wake/include
COVERAGE_MIN := 98

include ../../../tests/unit.mk
