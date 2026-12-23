cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Keep the build minimal: only what main pulls in.
idf_build_set_property(MINIMAL_BUILD ON)
project(esp32c3_ble_oc_controller)
