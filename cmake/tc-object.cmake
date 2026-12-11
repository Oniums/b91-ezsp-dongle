# Only the three key-exchange call sites in this version of the SDK are adapted.
# Other stack objects, including radio entropy and network-key generation, link normally.
execute_process(COMMAND "${tool}-ar" p "${lib}" ss_apsSecurityME.o OUTPUT_FILE "${out}.original" COMMAND_ERROR_IS_FATAL ANY)
file(SHA256 "${out}.original" digest)
if(NOT digest STREQUAL "f4580178319a250cd2e37274694cbf9c1b3e5761f6d0fea98badd7dbd906a2bc")
    message(FATAL_ERROR "Unrecognized Telink security object. Review the request and verify handlers for this SDK version.")
endif()
execute_process(COMMAND "${tool}-objcopy" "--remove-section=.gnu.lto_*"
    "${out}.original" "${out}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND python3 "${CMAKE_CURRENT_LIST_DIR}/tc-calls.py" "${out}" COMMAND_ERROR_IS_FATAL ANY)
configure_file("${lib}" "${remaining}" COPYONLY)
execute_process(COMMAND "${tool}-gcc-ar" d "${remaining}" ss_apsSecurityME.o COMMAND_ERROR_IS_FATAL ANY)
