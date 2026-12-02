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

set(expected_symbols
    "CLASS: outer::inner::Widget | ID:"
    "CLASS: outer::inner::Widget::Nested | ID:"
    "METHOD: outer::inner::Widget::Nested::run | ID:"
    "FUNCTION: outer::inner::freeFunction | ID:"
    "FUNCTION: (anonymous namespace)::internalFunction | ID:"
    "GlobalWidget::method | ID:"
)

foreach(expected_symbol IN LISTS expected_symbols)
    string(FIND "${parser_output}" "${expected_symbol}" symbol_position)

    if(symbol_position EQUAL -1)
        message(FATAL_ERROR
            "Missing expected qualified symbol: ${expected_symbol}")
    endif()
endforeach()
