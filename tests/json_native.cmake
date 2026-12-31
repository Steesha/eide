# Test the complete standalone module, or the JSON API as reached from an external project.
set(args)
if(DEFINED MODULE)
  list(APPEND args --module "${MODULE}")
endif()
foreach(cpu IN ITEMS win32 win64)
  execute_process(COMMAND "${ECC}" ir "${INPUT}" --target "${cpu}" ${args}
      RESULT_VARIABLE result OUTPUT_VARIABLE ir ERROR_VARIABLE errors TIMEOUT 90)
  if(NOT result STREQUAL "0" OR NOT ir MATCHES "target triple = ")
    message(FATAL_ERROR "${cpu} JSON IR generation failed (${result})\n${errors}")
  endif()
  # The core library registers constructors even in programs which never use them.
  # Only an actual call makes the JSON implementation depend on automation.
  if(ir MATCHES "(call|invoke) [^\n]*@e_(com|variant)_[a-zA-Z0-9_]+")
    message(FATAL_ERROR "${cpu} JSON calls automation: ${CMAKE_MATCH_0}")
  endif()
  if(ir MATCHES "asm sideeffect|MSScriptControl|Scripting[.]Dictionary")
    message(FATAL_ERROR "${cpu} JSON depends on ${CMAKE_MATCH_0}")
  endif()
endforeach()
