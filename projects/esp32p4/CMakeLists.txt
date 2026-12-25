# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# CherryUSB's MSC thread writes the firmware update to flash, its default stack (2 KB) is too small for that
idf_build_set_property(COMPILE_DEFINITIONS "CONFIG_USBDEV_MSC_STACKSIZE=4096" APPEND)

project(CherryDAP)

# build/CherryDAP.uf2 for the drag and drop update; family ID of the ESP32-P4, addresses start at 0
idf_build_get_property(build_dir BUILD_DIR)
idf_build_get_property(python PYTHON)
add_custom_target(cherrydap_uf2 ALL
    COMMAND ${python} ${CMAKE_CURRENT_SOURCE_DIR}/../HSLink-Pro/scripts/uf2conv.py
            -c -f 0x3D308E94 -b 0 -o ${build_dir}/CherryDAP.uf2 ${build_dir}/CherryDAP.bin
    DEPENDS gen_project_binary
    COMMENT "Convert to UF2"
    VERBATIM)
