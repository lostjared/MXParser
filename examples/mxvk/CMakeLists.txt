set(MXVK_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../MXVK" CACHE PATH "Path to the MXVK source checkout")
if(NOT EXISTS "${MXVK_SOURCE_DIR}/mxvk/include/mxvk/mxvk.hpp")
    message(FATAL_ERROR "Set MXVK_SOURCE_DIR to the MXVK source checkout")
endif()

set(EXAMPLES OFF)
set(PYTHON_MODULE OFF)
set(WITH_CUDA OFF CACHE STRING "MXVK CUDA support (AUTO, ON, OFF)")
set(WITH_EIGEN OFF CACHE STRING "MXVK Eigen support (AUTO, ON, OFF)")
set(WITH_MXWRITE OFF CACHE STRING "MXVK video writer support (AUTO, ON, OFF)")
set(WITH_MIXER OFF CACHE STRING "MXVK audio support (AUTO, ON, OFF)")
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
