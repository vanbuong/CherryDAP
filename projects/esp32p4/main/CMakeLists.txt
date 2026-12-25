# Plain GLOB (not GLOB_RECURSE): a recursive search from the repository root would also pick up
# the copy of dap_main.c that the CherryUSB package ships in managed_components/.
file(GLOB DAP_SOURCES "../../../DAP/Source/*.c")
file(GLOB CHERRYRB_SOURCES "../../../CherryRB/*.c")

set(SOURCES
    "main.c"
    "usb2uart.c"
    "settings.c"
    "console_cmds.c"
    "target_ctrl.c"
    "button.c"
    "status_led.c"
    "usb_strings.c"
    "swj_clock.c"
    "swj_clock_calc.c"
    "hid_comm.c"
    "hid_usb.c"
    "uf2_update.c"
    "bootuf2.c"
    "CJTAG_DP.c"
    "swd_host.c"
    "../../../dap_main.c"
    ${DAP_SOURCES}
    ${CHERRYRB_SOURCES}
    )

set(include_dirs
    "."
    "../../../"
    "../../../DAP/Include"
    "../../../CherryRB"
    )

idf_component_register(SRCS ${SOURCES}
                       INCLUDE_DIRS ${include_dirs}
                       REQUIRES esp_driver_gpio esp_driver_uart esp_timer nvs_flash console esp_app_format app_update esp_partition
                       WHOLE_ARCHIVE)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-const-variable -Wno-format -Wno-format-truncation -Wno-incompatible-pointer-types -Wno-maybe-uninitialized -Wno-type-limits)
