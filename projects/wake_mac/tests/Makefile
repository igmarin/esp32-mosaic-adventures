# Unit tests for the plain C modules and the screen controller. Build with: make -C projects/wake_mac/tests
# tests/unit.mk at the repository root has the rules and says what each variable is.

# Sources under test: every .c file under ../components, subfolders too, except these, which need
# ESP-IDF or GSP and are not linked into every test. platform_pc.c is the simulator's backend.
# A new module is measured without being listed here.
MODULE_SRCS := $(filter-out %/app_display.c %/app_presence.c %/app_wake.c %/platform_pc.c,\
	$(sort $(shell find ../components -name '*.c')))
MODULE_INCLUDES := -I../components/app_presence/include -I../components/app_wake/include
# The screen controller calls GSP, so only its own test links it, against the fake GSP.
CONTROLLER_TESTS := test_app_wake
CONTROLLER_SRCS := ../components/app_wake/app_wake.c
COVERAGE_MIN := 100

include ../../../tests/unit.mk
