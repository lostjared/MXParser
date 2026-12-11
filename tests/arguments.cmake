file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_DIR}/program.c" "int main(void) { return 7; }\n")
file(WRITE "${OUTPUT_DIR}/program 雪.c" "int main(void) { return 7; }\r\n")
file(WRITE "${OUTPUT_DIR}/expression.c" "1+2;\n")
file(WRITE "${OUTPUT_DIR}/session.txt" "main()\n:quit\n")
file(WRITE "${OUTPUT_DIR}/-program.c" "int main(void) { return 7; }\n")

foreach(pair IN ITEMS "s;syntax" "S;syntax-program" "c;check-program" "r;run-program" "p;print-result" "i;repl" "h;help")
    list(GET pair 0 short)
    list(GET pair 1 long)
    if(short STREQUAL "s")
        set(input "${OUTPUT_DIR}/expression.c")
    else()
        set(input "${OUTPUT_DIR}/program 雪.c")
    endif()
    execute_process(COMMAND "${PARSER}" "--${long}" "${input}"
        INPUT_FILE "${OUTPUT_DIR}/session.txt" WORKING_DIRECTORY "${OUTPUT_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE expected ERROR_VARIABLE errors TIMEOUT 10)
    if(NOT status EQUAL 0 OR NOT errors STREQUAL "")
        message(FATAL_ERROR "--${long} failed: ${status}\n${errors}")
    endif()
    foreach(form IN ITEMS positional short-file long-file attached-file)
        if(form STREQUAL "positional")
            set(args "${input}" "-${short}")
        elseif(form STREQUAL "short-file")
            set(args "-${short}" -f "${input}")
        elseif(form STREQUAL "long-file")
            set(args "-${short}" --file "${input}")
        else()
            set(args "-${short}" "--file=${input}")
        endif()
        execute_process(COMMAND "${PARSER}" ${args}
            INPUT_FILE "${OUTPUT_DIR}/session.txt" WORKING_DIRECTORY "${OUTPUT_DIR}"
            RESULT_VARIABLE status OUTPUT_VARIABLE actual ERROR_VARIABLE errors TIMEOUT 10)
        if(NOT status EQUAL 0 OR NOT actual STREQUAL expected OR NOT errors STREQUAL "")
            message(FATAL_ERROR "-${short} ${form} differs from --${long}: ${status}\n${actual}\n${errors}")
        endif()
    endforeach()
endforeach()

foreach(args IN ITEMS "--instructions" "--instructions=" "--instructions;-1" "--instructions;abc" "--instructions;1.2" "--instructions;0;--instructions;1" "--syntax-program;program.c;--instructions;0" "--unknown" "-x" "-f" "--file" "--file=" "--run-program" "-s" "-r;-c;program.c" "program.c;expression.c" "-f;program.c;program.c" "--repl=value" "--module;module.so" "--imports;header.ls-h" "--module=" "--imports=" "--module;module.so;--imports;header.ls-h;--syntax-program;program.c" "--module;a.so;--module;b.so;--imports;header.ls-h" "--module;a.so;--imports;a.ls-h;--imports;b.ls-h")
    execute_process(COMMAND "${PARSER}" ${args} WORKING_DIRECTORY "${OUTPUT_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    if(status EQUAL 0 OR errors STREQUAL "")
        message(FATAL_ERROR "Invalid arguments accepted: ${args}")
    endif()
endforeach()
execute_process(COMMAND "${PARSER}" -p -- -program.c WORKING_DIRECTORY "${OUTPUT_DIR}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT status EQUAL 0 OR NOT output STREQUAL "Result: 7\n" OR NOT errors STREQUAL "")
    message(FATAL_ERROR "End-of-options filename failed: ${status}\n${output}\n${errors}")
endif()

file(WRITE "${OUTPUT_DIR}/budget.c" "int main(void){int n=0;while(n<500)++n;return n;}\n")
execute_process(COMMAND "${PARSER}" --print-result --instructions 100 "${OUTPUT_DIR}/budget.c"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
if(status EQUAL 0 OR NOT errors MATCHES "instruction limit exceeded")
    message(FATAL_ERROR "Explicit instruction budget was not enforced: ${status}\n${errors}")
endif()
execute_process(COMMAND "${PARSER}" --print-result --instructions 0 "${OUTPUT_DIR}/budget.c"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT status EQUAL 0 OR NOT output STREQUAL "Result: 500\n" OR NOT errors STREQUAL "")
    message(FATAL_ERROR "Unlimited instruction budget failed: ${status}\n${output}\n${errors}")
endif()

function(check_eval expected)
    execute_process(COMMAND "${PARSER}" ${ARGN}
        WORKING_DIRECTORY "${OUTPUT_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    string(REPLACE "\r\n" "\n" output "${output}")
    if(NOT status EQUAL 0 OR NOT output STREQUAL expected OR NOT errors STREQUAL "")
        message(FATAL_ERROR "Inline evaluation failed: ${status}\n${output}\n${errors}")
    endif()
endfunction()

check_eval("42\n" -e "6 * 7")
check_eval("-42\n" "--eval=-6 * 7")
check_eval("" --eval "6 * 7\;")
check_eval("answer=42\n" --eval "{ int n=6*7\; lsprintf(\"answer=%d\\n\", n)\; }")
check_eval("answer=42\n" -e "printf(\"answer=%d\\n\", 42)\;")
check_eval("0\n" -e "argc" --)
check_eval("1\n" -e "argv[argc] == 0" -- first second)
check_eval("17\n" -e "(argc + 15)" -- --help --)

file(WRITE "${OUTPUT_DIR}/helper types.c" [=[
typedef struct { int value; } Item;
Item shared = { 38 };
]=])
file(APPEND "${OUTPUT_DIR}/helper types.c" "// This file ends without a newline.")
file(WRITE "${OUTPUT_DIR}/helper-functions.c" [=[
int add(int step) {
    shared.value += step;
    return shared.value;
}
]=])
file(WRITE "${OUTPUT_DIR}/helpers-main.c" [=[
int main(int argc, char **argv) {
    Item item = { add(argc) };
    lsprintf("%d|%d|%s\n", item.value, shared.value, argv[1]);
    return item.value;
}
]=])
check_eval("40\n" -e "add(argc)" -h "helper types.c" helper-functions.c -- first second)
check_eval("42\n" --helpers "helper types.c" helper-functions.c -e "add(4)")
check_eval("40|40|user\n" -r helpers-main.c -h "helper types.c" helper-functions.c -- user)
check_eval("40|40|user\nResult: 40\n" -p -f helpers-main.c --helpers "helper types.c" helper-functions.c -- user)

set(argument [=[quotes " and backslash \; hello
second line]=])
execute_process(COMMAND "${PARSER}" -e [=[lsprintf("%d|%s|%s|%s\n", argc, argv[0], argv[1], argv[2]);]=]
    -- "${argument}" "" "-f" WORKING_DIRECTORY "${OUTPUT_DIR}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT status EQUAL 0 OR NOT output STREQUAL "3|${argument}||-f\n" OR NOT errors STREQUAL "")
    message(FATAL_ERROR "Inline arguments did not round-trip: ${status}\n${output}\n${errors}")
endif()

file(WRITE "${OUTPUT_DIR}/main-args.c" [=[
int main(int argc, char **argv) {
    if (argv[argc] != 0) return 1;
    if (argc == 1) {
        lsprintf("%d|%s\n", argc, argv[0]);
        return 7;
    }
    if (argc != 5) return 2;
    lsprintf("%d|%s|%s|%s|%s|%s\n", argc, argv[0], argv[1], argv[2], argv[3], argv[4]);
    argv[3][0] = '+';
    argv[1] = argv[3];
    lsprintf("%s\n", argv[1]);
    return 7;
}
]=])
foreach(mode IN ITEMS -r -p)
    set(expected "5|main-args.c|${argument}||-f|--\n+f\n")
    if(mode STREQUAL "-p")
        string(APPEND expected "Result: 7\n")
    endif()
    execute_process(COMMAND "${PARSER}" "${mode}" main-args.c -- "${argument}" "" "-f" "--"
        WORKING_DIRECTORY "${OUTPUT_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    string(REPLACE "\r\n" "\n" output "${output}")
    if(NOT status EQUAL 0 OR NOT output STREQUAL expected OR NOT errors STREQUAL "")
        message(FATAL_ERROR "File arguments did not round-trip: ${status}\n${output}\n${errors}")
    endif()
endforeach()

foreach(mode IN ITEMS -r -p)
    set(expected "5|main-args.c|test 1.c||-f|--\n+f\n")
    if(mode STREQUAL "-p")
        string(APPEND expected "Result: 7\n")
    endif()
    execute_process(
        COMMAND "${PARSER}" -e [=[lsprintf("%c%s%c%s%c", 0, "-f", 0, "--", 0);]=]
        COMMAND "${PARSER}" "${mode}" main-args.c --args0 -- "test 1.c"
        WORKING_DIRECTORY "${OUTPUT_DIR}"
        RESULTS_VARIABLE statuses OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    string(REPLACE "\r\n" "\n" output "${output}")
    if(NOT statuses STREQUAL "0;0" OR NOT output STREQUAL expected OR NOT errors STREQUAL "")
        message(FATAL_ERROR "Streamed file arguments did not round-trip: ${statuses}\n${output}\n${errors}")
    endif()
endforeach()

execute_process(
    COMMAND "${PARSER}" -e [=[lsprintf("%s%c", "test 1.c", 0);]=]
    COMMAND "${PARSER}" --args0 -e [=[lsprintf("%d|%s|%d\n", argc, argv[0], argv[argc] == 0);]=]
    WORKING_DIRECTORY "${OUTPUT_DIR}"
    RESULTS_VARIABLE statuses OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT statuses STREQUAL "0;0" OR NOT output STREQUAL "1|test 1.c|1\n" OR NOT errors STREQUAL "")
    message(FATAL_ERROR "Streamed eval arguments did not round-trip: ${statuses}\n${output}\n${errors}")
endif()

file(WRITE "${OUTPUT_DIR}/empty-args" "")
execute_process(COMMAND "${PARSER}" --args0 -e argc INPUT_FILE "${OUTPUT_DIR}/empty-args"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT status EQUAL 0 OR NOT output STREQUAL "0\n" OR NOT errors STREQUAL "")
    message(FATAL_ERROR "Empty argument stream failed: ${status}\n${output}\n${errors}")
endif()

execute_process(COMMAND "${PARSER}" --args0 -e argc INPUT_FILE "${OUTPUT_DIR}/session.txt"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
if(NOT status EQUAL 1 OR NOT output STREQUAL "" OR NOT errors MATCHES "Unterminated argument")
    message(FATAL_ERROR "Unterminated argument stream was accepted: ${status}\n${output}\n${errors}")
endif()

foreach(input IN ITEMS ./main-args.c program.c)
    set(expected "Result: 7\n")
    if(input STREQUAL "./main-args.c")
        string(PREPEND expected "1|${input}\n")
    endif()
    execute_process(COMMAND "${PARSER}" -p -f "${input}"
        WORKING_DIRECTORY "${OUTPUT_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    string(REPLACE "\r\n" "\n" output "${output}")
    if(NOT status EQUAL 0 OR NOT output STREQUAL expected OR NOT errors STREQUAL "")
        message(FATAL_ERROR "File execution without arguments failed: ${status}\n${output}\n${errors}")
    endif()
endforeach()

function(check_eval_error diagnostic)
    execute_process(COMMAND "${PARSER}" ${ARGN}
        WORKING_DIRECTORY "${OUTPUT_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
    if(NOT status EQUAL 1 OR NOT output STREQUAL "" OR NOT errors MATCHES "${diagnostic}")
        message(FATAL_ERROR "Expected inline evaluation failure: ${status}\n${output}\n${errors}")
    endif()
endfunction()

check_eval_error("Expected Value" -e)
check_eval_error("Select only one mode" --repl -e "6 * 7")
check_eval_error("requires --run-program" --args0 --repl)
check_eval_error("only one source string" -e 1 --eval 2)
check_eval_error("input filename" -e "6 * 7" program.c)
check_eval_error("Could not open helper file: missing.c" -e "1" -h missing.c)
check_eval_error("--helpers requires" --check-program program.c --helpers helper-functions.c)
check_eval_error("^Exception:" -e "1 +")
check_eval_error("^Semantic error:" -e "missing()")
check_eval_error("division by zero" -e "1 / 0")
check_eval_error("instruction limit exceeded" -e "for (int n=0\; n<500\; ++n) {}" --instructions 100)
