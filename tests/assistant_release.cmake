# An isolated model/transport build only. Never place the synthetic descriptor
# beside a production host, or the SDK's real meter beside this fixture.
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef nonce)
set(stage "${ROOT}/price-${CASE}-${nonce}")
file(MAKE_DIRECTORY "${stage}")
file(COPY "${PROGRAM}" "${RUNTIME}" "${METER}" DESTINATION "${stage}")
get_filename_component(name "${PROGRAM}" NAME)
string(TIMESTAMP today "%Y-%m-%d" UTC)
string(TIMESTAMP year "%Y" UTC)
math(EXPR next "${year} + 1")
set(expiry "${next}0101")
set(model "DeepSeek-V4.1-Flash-1017")
set(state "blocked")
if(CASE STREQUAL "current")
    set(state "ready")
elseif(CASE STREQUAL "expired")
    set(expiry "20000101")
    set(today "1999-12-30")
elseif(CASE STREQUAL "mismatch")
    set(model "different-generation")
elseif(CASE STREQUAL "future")
    set(today "${next}-01-01")
elseif(NOT CASE STREQUAL "missing")
    message(FATAL_ERROR "Unrecognized price fixture")
endif()
if(NOT CASE STREQUAL "missing")
    file(WRITE "${stage}/assistant-release.json"
        "{\"version\":1,\"price\":{\"model\":\"deepseek-flash\",\"model_version\":\"${model}\","
        "\"protocol\":\"deepseek-responses-v1\",\"meter_profile\":\"deepseek-v41-responses-1017-v1\","
        "\"version\":\"release-until-${expiry}-isolated\",\"verified_utc\":\"${today}\","
        "\"input_nano_usd_per_token\":300,\"output_nano_usd_per_token\":1200,"
        "\"pricing_source\":\"https://api-docs.deepseek.com/quick_start/pricing/\","
        "\"protocol_source\":\"https://api-docs.deepseek.com/api/create-response/\"}}")
endif()
message(STATUS "Isolated release test ${stage}")
execute_process(COMMAND "${stage}/${name}" _ _ "${stage}/data" _ "daily-price-${state}"
    WORKING_DIRECTORY "${stage}" RESULT_VARIABLE code)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "Isolated price check ${CASE} failed (${code})")
endif()
