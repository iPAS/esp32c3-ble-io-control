# Host unit tests for the platform-independent modules.
#   cmake -S test/host -B test/host/build && cmake --build test/host/build
#   ctest --test-dir test/host/build --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(oc_host_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Werror -Wconversion -Wno-sign-conversion
                    -fsanitize=address,undefined -g)
add_link_options(-fsanitize=address,undefined)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
include_directories(${ROOT}/components/oc_proto/include
                    ${ROOT}/components/oc_ctrl/include)

add_executable(test_parser test_parser.c ${ROOT}/components/oc_proto/oc_proto.c)
add_executable(test_ctrl test_ctrl.c
               ${ROOT}/components/oc_ctrl/oc_ctrl_core.c
               ${ROOT}/components/oc_proto/oc_proto.c)
add_executable(test_outbox test_outbox.c
               ${ROOT}/components/oc_proto/oc_outbox.c
               ${ROOT}/components/oc_proto/oc_proto.c)

enable_testing()
add_test(NAME parser COMMAND test_parser)
add_test(NAME ctrl COMMAND test_ctrl)
add_test(NAME outbox COMMAND test_outbox)
