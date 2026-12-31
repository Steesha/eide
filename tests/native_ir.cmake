# Check the code that an actual consumer reaches, or a standalone module.
set(args)
if(DEFINED MODULE)
  list(APPEND args --module "${MODULE}")
endif()
foreach(cpu IN ITEMS win32 win64)
  execute_process(COMMAND "${ECC}" ir "${INPUT}" --target "${cpu}" ${args}
      RESULT_VARIABLE result OUTPUT_VARIABLE ir ERROR_VARIABLE errors TIMEOUT 90)
  if(NOT result STREQUAL "0" OR NOT ir MATCHES "target triple = ")
    message(FATAL_ERROR "${cpu} ${INPUT} IR generation failed (${result})\n${errors}")
  endif()
  # The core library registers constructors even in programs which never use them.
  # Only an actual call makes this implementation depend on automation.
  if(ir MATCHES "(call|invoke) [^\n]*@e_(com|variant)_[a-zA-Z0-9_]+")
    message(FATAL_ERROR "${cpu} ${INPUT} calls automation: ${CMAKE_MATCH_0}")
  endif()
  if(ir MATCHES "asm sideeffect|MSScriptControl|Scripting[.](Dictionary|FileSystemObject)|VBScript[.]RegExp|ADODB[.]Stream|MSXML2[.]XMLHTTP|WinHttp[.]WinHttpRequest|WIA[.]Image|CreateStreamOnHGlobal|GetHGlobalFromStream|OleLoadPicture|CoInitialize|CoCreateInstance|CoCreateGuid|StringFromGUID2|gzip[.]dll")
    message(FATAL_ERROR "${cpu} ${INPUT} depends on ${CMAKE_MATCH_0}")
  endif()
endforeach()
