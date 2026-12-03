# Fails the build if OBJ contains any SSE/AVX register use.
# Boot hooks run inside bootmgfw/winload where CR0.TS=1, so any XMM instruction faults.

if(NOT DEFINED DUMPBIN OR NOT DEFINED OBJ)
    message(FATAL_ERROR "DUMPBIN and OBJ must be defined")
endif()

execute_process(
    COMMAND "${DUMPBIN}" /NOLOGO /DISASM "${OBJ}"
    OUTPUT_VARIABLE _asm
    RESULT_VARIABLE _rc
)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "dumpbin /DISASM failed on ${OBJ}")
endif()

string(REGEX MATCH "[xyz]mm[0-9]+" _hit "${_asm}")
if(_hit)
    message(FATAL_ERROR "${OBJ}: '${_hit}' found; boot-path code must stay free of SSE/AVX")
endif()
