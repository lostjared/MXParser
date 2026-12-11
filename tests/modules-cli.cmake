file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_DIR}/native imports.ls-h" "__import__ int module_add(int left, int right);\n__import__ int module_count();\n")
file(WRITE "${OUTPUT_DIR}/session.txt" ":import \"${MODULE}\" \"${OUTPUT_DIR}/native imports.ls-h\"\nmodule_add(20,22)\nmodule_count()\n:import\n:import \"${MODULE}.missing\" \"${OUTPUT_DIR}/native imports.ls-h\"\nmodule_add(1,2)\n:reset\nmodule_add(1,2)\n:quit\n")
execute_process(COMMAND "${PARSER}" --repl INPUT_FILE "${OUTPUT_DIR}/session.txt"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT status EQUAL 0 OR NOT output STREQUAL "42\n0\n3\n" OR NOT errors MATCHES "usage: :import" OR NOT errors MATCHES "cannot load module" OR NOT errors MATCHES "Undeclared")
    message(FATAL_ERROR "REPL module import failed: ${status}\n${output}\n${errors}")
endif()
file(WRITE "${OUTPUT_DIR}/program.c" "int main(void){return module_add(20,22);}\n")
foreach(args IN ITEMS "--print-result;--module;${MODULE};--imports;${OUTPUT_DIR}/native imports.ls-h" "-p;-m;${MODULE};-H;${OUTPUT_DIR}/native imports.ls-h")
    execute_process(COMMAND "${PARSER}" ${args} "${OUTPUT_DIR}/program.c"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    string(REPLACE "\r\n" "\n" output "${output}")
    if(NOT status EQUAL 0 OR NOT output STREQUAL "Result: 42\n" OR NOT errors STREQUAL "")
        message(FATAL_ERROR "Program module import failed: ${status}\n${output}\n${errors}")
    endif()
endforeach()
file(WRITE "${OUTPUT_DIR}/preload.txt" "main()\n:quit\n")
execute_process(COMMAND "${PARSER}" --repl --module "${MODULE}" --imports "${OUTPUT_DIR}/native imports.ls-h" "${OUTPUT_DIR}/program.c"
    INPUT_FILE "${OUTPUT_DIR}/preload.txt" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT status EQUAL 0 OR NOT output STREQUAL "42\n" OR NOT errors STREQUAL "")
    message(FATAL_ERROR "Preloaded REPL module import failed: ${status}\n${output}\n${errors}")
endif()

get_filename_component(suffix "${MODULE}" EXT)
set(math "${OUTPUT_DIR}/libcli-math${suffix}")
set(scale "${OUTPUT_DIR}/libls-cli-scale${suffix}")
configure_file("${MODULE}" "${math}" COPYONLY)
configure_file("${MODULE}" "${scale}" COPYONLY)
file(WRITE "${OUTPUT_DIR}/cli-math.ls-h" "__import__ int module_add(int left, int right);\n")
file(WRITE "${OUTPUT_DIR}/cli-scale.ls-h" "__import__ double module_scale(int n, double factor, float offset);\n")
set(expression "cstd_abs(-9) + module_add(4,6) + (int)module_scale(6,3.5,2.0f)")
file(WRITE "${OUTPUT_DIR}/multi.c" "int main(void){return ${expression};}\n")
file(WRITE "${OUTPUT_DIR}/multi-repl.txt" "main()\n:quit\n")

function(check_modules label expected)
    execute_process(COMMAND "${PARSER}" ${ARGN} WORKING_DIRECTORY "${OUTPUT_DIR}"
        INPUT_FILE "${OUTPUT_DIR}/multi-repl.txt"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    string(REPLACE "\r\n" "\n" output "${output}")
    if(NOT status EQUAL 0 OR NOT output STREQUAL expected OR NOT errors STREQUAL "")
        message(FATAL_ERROR "${label} failed: ${status}\n${output}\n${errors}")
    endif()
endfunction()

check_modules("Program with three named modules" "Result: 42\n"
    --print-result --module "cstd,cli-math,cli-scale" multi.c)
check_modules("Eval with names and a library path" "42\n"
    -e "${expression}" -m "cstd, ${math}, cli-scale")
check_modules("Preloaded REPL with a header override" "42\n"
    --repl --module "cstd,cli-math,cli-scale" --imports ",${OUTPUT_DIR}/native imports.ls-h," multi.c)

function(reject_modules diagnostic)
    execute_process(COMMAND "${PARSER}" -e "0" ${ARGN} WORKING_DIRECTORY "${OUTPUT_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    if(NOT status EQUAL 1 OR NOT output STREQUAL "" OR NOT errors MATCHES "${diagnostic}")
        message(FATAL_ERROR "Expected module option error: ${status}\n${output}\n${errors}")
    endif()
endfunction()

reject_modules("must not be empty" --module "cstd,,cli-math")
reject_modules("one entry per module" --module "cstd,cli-math" --imports cli-math.ls-h)
reject_modules("Could not find the shared library for module 'missing-cli-module'" --module "cstd,missing-cli-module")
configure_file("${MODULE}" "${OUTPUT_DIR}/libcli-no-header${suffix}" COPYONLY)
reject_modules("Could not find an import header" --module "cstd,cli-no-header")
