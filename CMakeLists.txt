cmake_minimum_required(VERSION 3.24)
project(PascalFrameWarpLab VERSION 0.1.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "PascalFrameWarpLab currently targets Windows 10/11 with D3D12.")
endif()

add_executable(pascal-framewarp-lab
    src/main.cpp
)

target_compile_features(pascal-framewarp-lab PRIVATE cxx_std_17)
target_compile_definitions(pascal-framewarp-lab PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(pascal-framewarp-lab PRIVATE /W4 /permissive- /EHsc /utf-8)
target_link_libraries(pascal-framewarp-lab PRIVATE d3d12 dxgi d3dcompiler)

add_custom_command(TARGET pascal-framewarp-lab POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
            "$<TARGET_FILE_DIR:pascal-framewarp-lab>/shaders")

include(CTest)
if(BUILD_TESTING)
    add_test(NAME warp-smoke COMMAND pascal-framewarp-lab)
endif()
