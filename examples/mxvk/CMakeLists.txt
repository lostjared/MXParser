set(MXVK_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../MXVK" CACHE PATH "Path to the MXVK source checkout")
if(NOT EXISTS "${MXVK_SOURCE_DIR}/mxvk/include/mxvk/mxvk.hpp")
    message(FATAL_ERROR "Set MXVK_SOURCE_DIR to the MXVK source checkout")
endif()

set(EXAMPLES OFF)
set(PYTHON_MODULE OFF)
set(WITH_CUDA AUTO CACHE STRING "MXVK CUDA support (AUTO, ON, OFF)")
set(WITH_EIGEN OFF CACHE STRING "MXVK Eigen support (AUTO, ON, OFF)")
set(WITH_MXWRITE AUTO CACHE STRING "MXVK video writer support (AUTO, ON, OFF)")
set(WITH_MIXER AUTO CACHE STRING "MXVK audio support (AUTO, ON, OFF)")
if(MSVC AND NOT CMAKE_CONFIGURATION_TYPES)
    # MXVK sets its single-config build type from DEBUG_MODE. Match the MSVC runtime of ls-mxvk.
    string(TOUPPER "${CMAKE_BUILD_TYPE}" mxparser_build_type)
    if(mxparser_build_type STREQUAL "DEBUG")
        set(DEBUG_MODE ON)
    else()
        set(DEBUG_MODE OFF)
    endif()
endif()
add_subdirectory("${MXVK_SOURCE_DIR}" engine EXCLUDE_FROM_ALL)

add_library(ls-mxvk SHARED mxvk.cpp)
set_target_properties(ls-mxvk PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
if(WIN32)
    set_target_properties(ls-mxvk PROPERTIES PREFIX "")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(ls-mxvk PRIVATE "LINKER:--exclude-libs,ALL")
endif()
target_link_libraries(ls-mxvk PRIVATE mxvk::mxvk)
mxparser_warnings(ls-mxvk)

set(mxvk_assets_target_dir "$<TARGET_FILE_DIR:ls-mxvk>/data")
set(mxvk_image_shaders)
foreach(stage IN ITEMS vert frag)
    set(shader "${CMAKE_CURRENT_SOURCE_DIR}/shaders/image.${stage}")
    set(spirv "${CMAKE_CURRENT_BINARY_DIR}/image.${stage}.spv")
    add_custom_command(OUTPUT "${spirv}"
        COMMAND "${GLSLC_EXECUTABLE}" "${shader}" -o "${spirv}"
        DEPENDS "${shader}"
        VERBATIM)
    list(APPEND mxvk_image_shaders "${spirv}")
endforeach()

add_custom_target(ls-mxvk-assets
    COMMAND ${CMAKE_COMMAND} -E make_directory "${mxvk_assets_target_dir}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${MXVK_SOURCE_DIR}/mxvk/data/default.ttf" ${mxvk_image_shaders} "${mxvk_assets_target_dir}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_BINARY_DIR}/engine/mxvk/shaders"
        "${mxvk_assets_target_dir}"
    DEPENDS ls-mxvk ${mxvk_image_shaders}
    VERBATIM)
add_dependencies(ls-mxvk-assets mxvk_shaders)

add_custom_target(ls-mxvk-image-assets
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/data/image.png" "${mxvk_assets_target_dir}"
    VERBATIM)
add_dependencies(ls-mxvk-image-assets ls-mxvk-assets)

set(mxvk_console_source "${MXVK_SOURCE_DIR}/examples/console_demo/data")
set(mxvk_console_data "$<TARGET_FILE_DIR:ls-mxvk>/console-demo/data")
set(mxvk_console_shaders)
foreach(name IN ITEMS sprite.vert background_pulse.frag)
    set(shader "${mxvk_console_source}/${name}")
    set(spirv "${CMAKE_CURRENT_BINARY_DIR}/console-demo/${name}.spv")
    add_custom_command(OUTPUT "${spirv}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/console-demo"
        COMMAND "${GLSLC_EXECUTABLE}" "${shader}" -o "${spirv}"
        DEPENDS "${shader}"
        VERBATIM)
    list(APPEND mxvk_console_shaders "${spirv}")
endforeach()

add_custom_target(ls-mxvk-console-assets
    COMMAND ${CMAKE_COMMAND} -E make_directory "${mxvk_console_data}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${mxvk_console_source}/background.png" "${mxvk_console_source}/font.ttf"
        ${mxvk_console_shaders} "${mxvk_console_data}"
    DEPENDS ${mxvk_console_shaders}
    VERBATIM)

set(mxvk_darkside_source "${MXVK_SOURCE_DIR}/python-examples/darkside")
set(mxvk_darkside_data "$<TARGET_FILE_DIR:ls-mxvk>/darkside/data")
set(mxvk_darkside_shaders)
foreach(name IN ITEMS dark.vert dark.frag beam3d.vert beam3d.frag gradient_mix.frag)
    set(shader "${mxvk_darkside_source}/shaders/${name}")
    set(spirv "${CMAKE_CURRENT_BINARY_DIR}/${name}.spv")
    add_custom_command(OUTPUT "${spirv}"
        COMMAND "${GLSLC_EXECUTABLE}" "${shader}" -o "${spirv}"
        DEPENDS "${shader}"
        VERBATIM)
    list(APPEND mxvk_darkside_shaders "${spirv}")
endforeach()

add_custom_target(ls-mxvk-darkside-assets
    COMMAND ${CMAKE_COMMAND} -E make_directory "${mxvk_darkside_data}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${mxvk_darkside_source}/data/beam.obj"
        "${mxvk_darkside_source}/data/pyramid.obj"
        "${mxvk_darkside_source}/data/font.ttf"
        ${mxvk_darkside_shaders} "${mxvk_darkside_data}"
    DEPENDS ${mxvk_darkside_shaders}
    VERBATIM)

install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/engine/mxvk/shaders/"
    DESTINATION ${CMAKE_INSTALL_BINDIR}/data
    FILES_MATCHING PATTERN "*.spv")
install(FILES "${MXVK_SOURCE_DIR}/mxvk/data/default.ttf" DESTINATION ${CMAKE_INSTALL_BINDIR}/data)

set(circuit_stack_dir "${PROJECT_BINARY_DIR}/circuit-stack")
set(circuit_stack_shader "${circuit_stack_dir}/field.frag.spv")
set(circuit_stack_asset_names block_ltblue.png block_green.png block_yellow.png
    block_purple.png block_red.png block_orange.png block_dblue.png block_gray.png
    psychedelic_background.png)
set(circuit_stack_assets)
foreach(name IN LISTS circuit_stack_asset_names)
    list(APPEND circuit_stack_assets "${MXVK_SOURCE_DIR}/examples/tetris/data/${name}")
endforeach()
add_custom_command(OUTPUT "${circuit_stack_shader}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${circuit_stack_dir}"
    COMMAND "${GLSLC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/circuit-stack.frag" -o "${circuit_stack_shader}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/circuit-stack.frag"
    VERBATIM)
add_custom_target(ls-mxvk-circuit-stack-assets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${circuit_stack_assets} "${circuit_stack_dir}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MXVK_SOURCE_DIR}/LICENSE" "${circuit_stack_dir}/MXVK-LICENSE.txt"
    DEPENDS "${circuit_stack_shader}" ${circuit_stack_assets} "${MXVK_SOURCE_DIR}/LICENSE"
    VERBATIM)
install(FILES circuit-stack.c DESTINATION "${CMAKE_INSTALL_DATADIR}/ls-c/examples/mxvk")
install(DIRECTORY "${circuit_stack_dir}/" DESTINATION "${CMAKE_INSTALL_DATADIR}/ls-c/examples/mxvk/circuit-stack"
    FILES_MATCHING PATTERN "*.spv" PATTERN "*.png" PATTERN "MXVK-LICENSE.txt")
