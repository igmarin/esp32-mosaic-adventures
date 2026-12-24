# Unit tests for the plain C modules. Build with: make -C projects/wake_mac/tests
# tests/unit.mk at the repository root has the rules and says what each variable is.

# Module sources and include directories under test.
MODULE_SRCS := ../components/app_presence/presence_model.c ../components/app_presence/presence_sensor.c \
	../components/app_wake/wake_screen.c
MODULE_INCLUDES := -I../components/app_presence/include -I../components/app_wake/include
COVERAGE_MIN := 98

include ../../../tests/unit.mk
