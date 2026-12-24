# Unit tests for the plain C modules and the screen controller. Build with: make -C projects/tuner/tests
# tests/unit.mk at the repository root has the rules and says what each variable is.

# Module sources and include directories under test.
MODULE_SRCS := ../components/app_pitch/app_pitch.c ../components/app_pitch/window_assembler.c \
	../components/app_pitch/motor_mute.c ../components/app_tuner/tuner_model.c ../components/app_tuner/tuner_screen.c
MODULE_INCLUDES := -I../components/app_pitch/include -I../components/app_pitch/private_include \
	-I../components/app_tuner/include
# The screen controller calls GSP, so only its own test links it, against the fake GSP.
CONTROLLER_TESTS := test_app_tuner
CONTROLLER_SRCS := ../components/app_tuner/app_tuner.c
COVERAGE_MIN := 99

include ../../../tests/unit.mk
