if(NOT DEFINED PARSER_EXECUTABLE OR NOT DEFINED SOURCE_FILE OR
   NOT DEFINED EXPECTED_EDGES)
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

if(NOT parser_error STREQUAL "")
    message(FATAL_ERROR "Parser reported unresolved relationships: ${parser_error}")
endif()

execute_process(
    COMMAND "${PARSER_EXECUTABLE}" "${SOURCE_FILE}"
    RESULT_VARIABLE repeat_result
    OUTPUT_VARIABLE repeat_output
    ERROR_VARIABLE repeat_error
)

if(NOT repeat_result EQUAL 0 OR NOT repeat_error STREQUAL "")
    message(FATAL_ERROR "Repeated parser run failed: ${repeat_error}")
endif()

if(NOT parser_output STREQUAL repeat_output)
    message(FATAL_ERROR "Parser output, including relationship IDs, was not deterministic")
endif()

string(REPLACE "," ";" expected_edges "${EXPECTED_EDGES}")
string(REGEX MATCHALL "INHERITS: ID: [0-9a-f]+" relationship_matches
       "${parser_output}")
list(LENGTH relationship_matches actual_edge_count)
list(LENGTH expected_edges expected_edge_count)

if(NOT actual_edge_count EQUAL expected_edge_count)
    message(FATAL_ERROR
        "Expected ${expected_edge_count} inheritance edges, found ${actual_edge_count}")
endif()

set(relationship_ids "")

foreach(edge IN LISTS expected_edges)
    string(REPLACE "|" ";" endpoints "${edge}")
    list(GET endpoints 0 source_name)
    list(GET endpoints 1 target_name)

    set(edge_pattern
        "INHERITS: ID: ([0-9a-f]+) \\| Source: ${source_name} \\[([0-9a-f]+)\\] -> ${target_name} \\[([0-9a-f]+)\\]")
    string(REGEX MATCH "${edge_pattern}" edge_match "${parser_output}")

    if(edge_match STREQUAL "")
        message(FATAL_ERROR
            "Missing inheritance edge ${source_name} -> ${target_name}")
    endif()

    set(relationship_id "${CMAKE_MATCH_1}")
    set(source_id "${CMAKE_MATCH_2}")
    set(target_id "${CMAKE_MATCH_3}")

    string(REGEX MATCH
        "CLASS: ${source_name} \\| ID: ${source_id}"
        source_symbol_match "${parser_output}")
    string(REGEX MATCH
        "CLASS: ${target_name} \\| ID: ${target_id}"
        target_symbol_match "${parser_output}")

    if(source_symbol_match STREQUAL "" OR target_symbol_match STREQUAL "")
        message(FATAL_ERROR
            "Inheritance endpoints do not match extracted symbol IDs for ${source_name} -> ${target_name}")
    endif()

    list(APPEND relationship_ids "${relationship_id}")
endforeach()

list(REMOVE_DUPLICATES relationship_ids)
list(LENGTH relationship_ids unique_relationship_count)

if(NOT unique_relationship_count EQUAL expected_edge_count)
    message(FATAL_ERROR "Inheritance relationship IDs are not unique")
endif()
