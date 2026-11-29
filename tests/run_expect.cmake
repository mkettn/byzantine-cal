# Usage: cmake -DEXE=<exe> -DARGS=<a|b> -DCODE=<exit code> [-DREGEX=<regex>] -P run_expect.cmake
# Arguments are separated by "|". With -DOUT_FILE=<file> -DOUT_REGEX=<regex> the
# file written by the program is checked as well (it is removed first), and with
# -DOUT_ABSENT=<regex> the file must not match it. -DOUT_HEX=<regex> and -DOUT_HEX_ABSENT=<regex>
# check its bytes written as hex digits.
if(DEFINED OUT_FILE)
  file(REMOVE ${OUT_FILE})
endif()

if(DEFINED ARGS)
  string(REPLACE "|" ";" ARGS "${ARGS}")
endif()
execute_process(COMMAND ${EXE} ${ARGS}
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL CODE)
  message(FATAL_ERROR "expected exit ${CODE}, got ${rc}\n${out}${err}")
endif()
if(DEFINED REGEX AND NOT "${out}${err}" MATCHES "${REGEX}")
  message(FATAL_ERROR "output does not match '${REGEX}':\n${out}${err}")
endif()
if(DEFINED OUT_FILE)
  file(READ ${OUT_FILE} written)
  if(NOT written MATCHES "${OUT_REGEX}")
    message(FATAL_ERROR "${OUT_FILE} does not match '${OUT_REGEX}':\n${written}")
  endif()
  if(DEFINED OUT_HEX OR DEFINED OUT_HEX_ABSENT)   # the bytes: two hex digits each, so the pattern starts with ^(..)*
    file(READ ${OUT_FILE} bytes HEX)
    if(DEFINED OUT_HEX AND NOT bytes MATCHES "${OUT_HEX}")
      message(FATAL_ERROR "the bytes of ${OUT_FILE} do not match '${OUT_HEX}'")
    endif()
    if(DEFINED OUT_HEX_ABSENT AND bytes MATCHES "${OUT_HEX_ABSENT}")
      message(FATAL_ERROR "the bytes of ${OUT_FILE} match '${OUT_HEX_ABSENT}', which must not be there")
    endif()
  endif()
  if(DEFINED OUT_ABSENT AND written MATCHES "${OUT_ABSENT}")
    message(FATAL_ERROR "${OUT_FILE} matches '${OUT_ABSENT}', which must not be there:\n${written}")
  endif()
endif()
