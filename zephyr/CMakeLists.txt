cmake_minimum_required(VERSION 3.13.1)

# OwnTech modules bundled with the project (zephyr/modules/*).
file(GLOB module_dirs LIST_DIRECTORIES true "${CMAKE_CURRENT_LIST_DIR}/modules/*")
foreach(module_dir IN LISTS module_dirs)
    if(EXISTS "${module_dir}/zephyr/CMakeLists.txt")
        list(APPEND ZEPHYR_EXTRA_MODULES "${module_dir}")
    endif()
endforeach()
list(SORT ZEPHYR_EXTRA_MODULES)
list(APPEND BOARD_ROOT "${CMAKE_CURRENT_LIST_DIR}")

set(BOARD spin@1_2_0)
set(SHIELD twist_v1_4_2)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(consensus_ps_pwm_twist_v4)

target_sources(app PRIVATE
    ../src/main.cpp
    ../src/control.cpp
    ../src/pspwm.cpp
    ../src/rs485_link.cpp
    ../src/measurements.cpp
    ../src/protection.cpp
    ../src/hrtim_diag.cpp
)
# include/: build configuration and board registry.
# lib/mmc_core/include: hardware-free core, also compiled by the host tests.
zephyr_include_directories(../include ../src ../lib/mmc_core/include)
