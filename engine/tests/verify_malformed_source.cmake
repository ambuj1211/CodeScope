if(NOT DEFINED PARSER_EXECUTABLE OR NOT DEFINED SOURCE_FILE)
    message(FATAL_ERROR "Parser test arguments are incomplete")
endif()

execute_process(
    COMMAND "${PARSER_EXECUTABLE}" "${SOURCE_FILE}"
    RESULT_VARIABLE parser_result
    OUTPUT_VARIABLE parser_output
    ERROR_VARIABLE parser_error
)

if(NOT parser_result EQUAL 0)
    message(FATAL_ERROR "Parser failed: ${parser_error}")
endif()

if(NOT parser_output MATCHES "Has syntax errors: Yes")
    message(FATAL_ERROR "Parser did not identify malformed source")
endif()

if(NOT parser_error MATCHES "at line [0-9]+, column [0-9]+")
    message(FATAL_ERROR "Parser did not report a source location")
endif()

string(FIND "${parser_output}" "CLASS: Stable | ID:" stable_symbol)
if(stable_symbol EQUAL -1)
    message(FATAL_ERROR "Parser did not retain recoverable preceding symbols")
endif()
