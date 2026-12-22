cmake_minimum_required(VERSION 3.24)
project(PascalFrameWarpLab VERSION 0.2.0 LANGUAGES CXX)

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

# Compile both SM 5.0 entry points without requiring a physical D3D12 device.
add_executable(warp-shader-check tests/shader_compile.cpp)
target_compile_features(warp-shader-check PRIVATE cxx_std_17)
target_compile_definitions(warp-shader-check PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(warp-shader-check PRIVATE /W4 /permissive- /EHsc /utf-8)
target_link_libraries(warp-shader-check PRIVATE d3dcompiler)
add_custom_command(TARGET warp-shader-check POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
            "$<TARGET_FILE_DIR:warp-shader-check>/shaders")

include(CTest)
if(BUILD_TESTING)
    add_test(NAME warp-shader-compile COMMAND warp-shader-check)
    add_test(NAME warp-gpu-smoke COMMAND pascal-framewarp-lab)
    set_tests_properties(warp-gpu-smoke PROPERTIES LABELS "gpu" TIMEOUT 60)
endif()
