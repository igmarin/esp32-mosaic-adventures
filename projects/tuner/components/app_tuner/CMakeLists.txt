idf_component_register(SRCS "app_tuner.c" "tuner_model.c" "tuner_screen.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp)
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/gsp_bundle.cmake")
mosaico_gsp_add_ui_bundle(${COMPONENT_LIB} "ui/main.json")
