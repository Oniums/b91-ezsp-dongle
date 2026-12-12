cmake_minimum_required(VERSION 3.20)
set(TELINK_SDK "${CMAKE_CURRENT_SOURCE_DIR}/sdk" CACHE PATH "Root of Telink Zigbee SDK 3.7.2.0")
if(NOT EXISTS "${TELINK_SDK}/zigbee/lib/riscv/libzb_coordinator.a")
    message(FATAL_ERROR "Set TELINK_SDK to the SDK directory containing zigbee/, platform/ and proj/.")
endif()
find_program(B91_GCC riscv32-elf-gcc REQUIRED)
get_filename_component(TOOL_BIN "${B91_GCC}" DIRECTORY)
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_C_COMPILER "${B91_GCC}")
set(CMAKE_ASM_COMPILER "${B91_GCC}")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(b91_ezsp_dongle C ASM)
if(NOT CMAKE_C_COMPILER_VERSION MATCHES "^7[.]4[.]")
    message(FATAL_ERROR "sampleGW_b91 requires Telink D25F GCC 7.4. Found ${CMAKE_C_COMPILER_VERSION}.")
endif()

set(S "${TELINK_SDK}")
set(GW "${S}/apps/sampleGW")
set(image b91-ezsp)
set(sources)
foreach(dir apps/common apps/sampleGW platform/chip_b91 platform/services/b91 proj zbhci zigbee)
    file(GLOB_RECURSE group CONFIGURE_DEPENDS "${S}/${dir}/*.c")
    list(APPEND sources ${group})
endforeach()
list(REMOVE_ITEM sources "${GW}/sampleGatewayEpCfg.c" "${GW}/sampleGateway.c"
    "${GW}/zb_appCb.c" "${S}/zigbee/bdb/bdb.c" "${S}/zigbee/zdo/zdp.c" "${S}/proj/drivers/usb/app/usbcdc.c"
    "${S}/zbhci/usbCDC/zbhci_usb_cdc.c")
# Replace the SDK panel and ZCL callbacks at their original link positions.
foreach(source app_ui.c zcl_sampleGatewayCb.c)
    list(FIND sources "${GW}/${source}" source_index)
    if(source_index EQUAL -1)
        message(FATAL_ERROR "Missing sampleGW source: ${source}")
    endif()
    list(REMOVE_AT sources ${source_index})
    list(INSERT sources ${source_index} "${CMAKE_CURRENT_SOURCE_DIR}/firmware/${source}")
endforeach()
set(coordinator_lib "${S}/zigbee/lib/riscv/libzb_coordinator.a")
set(tc_object "${CMAKE_CURRENT_BINARY_DIR}/tc-exchange.o")
set(tc_archive "${CMAKE_CURRENT_BINARY_DIR}/libcoordinator-host.a")
add_custom_command(OUTPUT "${tc_object}" "${tc_archive}"
    COMMAND ${CMAKE_COMMAND} "-Dtool=${TOOL_BIN}/riscv32-elf" "-Dlib=${coordinator_lib}" "-Dout=${tc_object}" "-Dremaining=${tc_archive}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/tc-object.cmake"
    DEPENDS "${coordinator_lib}" cmake/tc-object.cmake cmake/tc-calls.py VERBATIM)
add_executable(${image} "${tc_object}" firmware/security.c firmware/edscan.c firmware/peers.c firmware/sampleGatewayEpCfg.c firmware/sampleGateway.c firmware/zb_appCb.c
    firmware/bdb.c firmware/update.c firmware/interpan.c firmware/gp_host.c firmware/usb_serial.c firmware/usbcdc.c firmware/zdp.c firmware/ash.c firmware/ezsp.c firmware/radio.c ${sources}
    "${S}/platform/boot/b91/cstartup_b91.S" "${S}/platform/boot/link_cfg.S")
set_target_properties(${image} PROPERTIES SUFFIX ".elf")
target_include_directories(${image} PRIVATE firmware "${S}/zigbee/bdb" "${S}/proj/drivers/usb/app" "${S}/apps/common" "${GW}"
    "${S}/platform/chip_b91" "${S}/platform/riscv" "${S}/platform" "${S}/proj/common"
    "${S}/proj" "${S}/zigbee/common/includes" "${S}/zigbee/zbapi" "${S}/zigbee/bdb/includes"
    "${S}/zigbee/gp" "${S}/zigbee/zcl" "${S}/zigbee/ota" "${S}/zbhci")
target_compile_definitions(${image} PRIVATE MCU_CORE_B91=1 COORDINATOR=1 __PROJECT_TL_GW__=1 DEBUG_BAUDRATE=115200)
set(cpu -mcpu=d25f -mext-dsp -mabi=ilp32f)
target_compile_options(${image} PRIVATE ${cpu} -O2 -ffunction-sections -fdata-sections
    -fomit-frame-pointer -fno-strict-aliasing $<$<COMPILE_LANGUAGE:C>:-std=gnu99>)
set(linker "${S}/platform/boot/b91/boot_b91.link")
set_property(TARGET ${image} APPEND PROPERTY LINK_DEPENDS "${linker}")
target_link_options(${image} PRIVATE ${cpu} -Wl,--wrap=rf_startEDScan,--wrap=rf_stopEDScan,--wrap=generateIEEEAddr,--wrap=usbdesc_get_serial,--wrap=aps_interPanDataIndCb,--wrap=af_dataSend -fuse-ld=bfd -nostartfiles "-T${linker}" -Wl,--gc-sections "-Wl,-Map,${image}.map")
target_link_libraries(${image} PRIVATE -Wl,--start-group "${tc_archive}"
    "${S}/platform/lib/libdrivers_b91.a" "${S}/platform/riscv/libfirmware_encrypt.a" -Wl,--end-group)
# The vendor postprocessor updates the image length and appends the firmware check.
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${image}.bin"
    COMMAND "${TOOL_BIN}/riscv32-elf-objcopy" -S -O binary "$<TARGET_FILE:${image}>" "${image}.tmp.bin"
    COMMAND ${CMAKE_COMMAND} -E copy "${S}/tools/tl_check_fw2.out" tl_check_fw2.out
    COMMAND chmod u+x tl_check_fw2.out
    COMMAND ./tl_check_fw2.out "${image}.tmp.bin"
    COMMAND ${CMAKE_COMMAND} -E rename "${image}.tmp.bin" "${image}.bin"
    DEPENDS ${image} "${S}/tools/tl_check_fw2.out" VERBATIM)
add_custom_target(binary ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${image}.bin")
