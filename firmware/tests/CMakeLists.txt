# PC unit tests for HAL-independent firmware modules (host GCC, not the ARM toolchain).
# From firmware/:  cmake -S tests -B build/tests && cmake --build build/tests && ctest --test-dir build/tests
cmake_minimum_required(VERSION 3.22)
project(digmo_tnc_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Werror -fsanitize=address,undefined)
add_link_options(-fsanitize=address,undefined)

set(APP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../app)

# Modem code runs per sample on a single-precision FPU: flag any implicit float -> double.
file(GLOB MODEM_SRCS ${APP_DIR}/modem/*.c)
set_source_files_properties(${MODEM_SRCS} PROPERTIES COMPILE_OPTIONS -Wdouble-promotion)

enable_testing()

add_executable(test_indicator test_indicator.c ${APP_DIR}/ui/indicator.c)
target_include_directories(test_indicator PRIVATE ${APP_DIR}/ui)
add_test(NAME indicator COMMAND test_indicator)

add_executable(test_watchdog test_watchdog.c ${APP_DIR}/rtos/watchdog.c)
target_include_directories(test_watchdog PRIVATE ${APP_DIR}/rtos)
add_test(NAME watchdog COMMAND test_watchdog)

add_executable(test_diag test_diag.c ${APP_DIR}/diag/diag.c)
target_include_directories(test_diag PRIVATE ${APP_DIR}/diag)
add_test(NAME diag COMMAND test_diag)

add_executable(test_adc_conv test_adc_conv.c ${APP_DIR}/audio/adc_conv.c)
target_include_directories(test_adc_conv PRIVATE ${APP_DIR}/audio)
add_test(NAME adc_conv COMMAND test_adc_conv)

add_executable(test_load_stats test_load_stats.c ${APP_DIR}/rtos/load_stats.c)
target_include_directories(test_load_stats PRIVATE ${APP_DIR}/rtos)
add_test(NAME load_stats COMMAND test_load_stats)

add_executable(test_crc16 test_crc16.c ${APP_DIR}/ax25/crc16.c)
target_include_directories(test_crc16 PRIVATE ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_crc16 PRIVATE m)
add_test(NAME crc16 COMMAND test_crc16)

# The bootloader builds crc16.c with CRC16_SMALL (nibble table): same tests, same results.
add_executable(test_crc16_small test_crc16.c ${APP_DIR}/ax25/crc16.c)
target_include_directories(test_crc16_small PRIVATE ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(test_crc16_small PRIVATE CRC16_SMALL)
add_test(NAME crc16_small COMMAND test_crc16_small)

add_executable(test_ax25_call test_ax25_call.c ${APP_DIR}/ax25/ax25_call.c)
target_include_directories(test_ax25_call PRIVATE ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ax25_call COMMAND test_ax25_call)

add_executable(test_digi test_digi.c ${APP_DIR}/ax25/digi.c ${APP_DIR}/ax25/ax25_call.c
               ${APP_DIR}/ax25/crc16.c)
target_include_directories(test_digi PRIVATE ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME digi COMMAND test_digi)

add_executable(test_hdlc test_hdlc.c ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c)
target_include_directories(test_hdlc PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_hdlc PRIVATE m)
add_test(NAME hdlc COMMAND test_hdlc)

add_executable(test_rs test_rs.c ${APP_DIR}/modem/rs.c)
target_include_directories(test_rs PRIVATE ${APP_DIR}/modem ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME rs COMMAND test_rs)

add_executable(test_fx25 test_fx25.c ${APP_DIR}/modem/fx25.c ${APP_DIR}/modem/rs.c
               ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c)
target_include_directories(test_fx25 PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME fx25 COMMAND test_fx25)

add_executable(test_afsk_mod test_afsk_mod.c ${APP_DIR}/modem/afsk_sine.c ${APP_DIR}/modem/afsk_mod.c)
target_include_directories(test_afsk_mod PRIVATE ${APP_DIR}/modem ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_afsk_mod PRIVATE m)
add_test(NAME afsk_mod COMMAND test_afsk_mod)

add_executable(test_fsk9600 test_fsk9600.c ${APP_DIR}/modem/fsk9600_mod.c
               ${APP_DIR}/modem/fsk9600_demod.c ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c)
target_include_directories(test_fsk9600 PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_fsk9600 PRIVATE m)
add_test(NAME fsk9600 COMMAND test_fsk9600)

add_executable(test_m17 test_m17.c ${APP_DIR}/modem/m17_fec.c ${APP_DIR}/modem/m17_bridge.c
               ${APP_DIR}/modem/m17_mod.c ${APP_DIR}/modem/m17_demod.c ${APP_DIR}/ax25/ax25_call.c)
target_include_directories(test_m17 PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_m17 PRIVATE m)
add_test(NAME m17 COMMAND test_m17)

add_executable(test_afsk_demod test_afsk_demod.c sim.c ${APP_DIR}/modem/afsk_sine.c
               ${APP_DIR}/modem/afsk_mod.c ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c
               ${APP_DIR}/modem/afsk_demod.c)
target_include_directories(test_afsk_demod PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_afsk_demod PRIVATE m)
add_test(NAME afsk_demod COMMAND test_afsk_demod)

add_executable(test_modem_rx test_modem_rx.c sim.c ${APP_DIR}/modem/afsk_sine.c
               ${APP_DIR}/modem/afsk_mod.c ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c
               ${APP_DIR}/ax25/ax25_call.c ${APP_DIR}/modem/afsk_demod.c
               ${APP_DIR}/modem/fsk9600_demod.c ${APP_DIR}/modem/m17_fec.c
               ${APP_DIR}/modem/m17_bridge.c ${APP_DIR}/modem/m17_demod.c
               ${APP_DIR}/modem/decim4.c ${APP_DIR}/modem/modem_rx.c ${APP_DIR}/modem/bpf_fir.c
               ${APP_DIR}/modem/rs.c ${APP_DIR}/modem/fx25.c)
target_include_directories(test_modem_rx PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_modem_rx PRIVATE m)
add_test(NAME modem_rx COMMAND test_modem_rx)

set(WAV_DECODE_SRCS wav.c tnc2.c wav_decode.c sim.c ${APP_DIR}/modem/afsk_sine.c
    ${APP_DIR}/modem/afsk_mod.c ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c
    ${APP_DIR}/ax25/ax25_call.c ${APP_DIR}/modem/afsk_demod.c ${APP_DIR}/modem/fsk9600_demod.c
    ${APP_DIR}/modem/m17_fec.c ${APP_DIR}/modem/m17_bridge.c ${APP_DIR}/modem/m17_demod.c
    ${APP_DIR}/modem/decim4.c ${APP_DIR}/modem/modem_rx.c ${APP_DIR}/modem/bpf_fir.c
    ${APP_DIR}/modem/rs.c ${APP_DIR}/modem/fx25.c)

# Benchmark tool (not a ctest): wav_decode [-v] [-c channel] file.wav
add_executable(wav_decode wav_decode_main.c ${WAV_DECODE_SRCS})
target_include_directories(wav_decode PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wav_decode PRIVATE m)

# Benchmark tool (not a ctest): noise1200 [noise|lock|false] — white noise / DCD of the 1200 path
add_executable(noise1200 noise1200_main.c ${WAV_DECODE_SRCS})
target_include_directories(noise1200 PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(noise1200 PRIVATE m)

add_executable(test_wav_decode test_wav_decode.c ${WAV_DECODE_SRCS}
               ${APP_DIR}/modem/fsk9600_mod.c ${APP_DIR}/modem/m17_mod.c)
target_include_directories(test_wav_decode PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_wav_decode PRIVATE m)
add_test(NAME wav_decode COMMAND test_wav_decode)

add_executable(test_bpf_fir test_bpf_fir.c ${APP_DIR}/modem/bpf_fir.c)
target_include_directories(test_bpf_fir PRIVATE ${APP_DIR}/modem ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_bpf_fir PRIVATE m)
add_test(NAME bpf_fir COMMAND test_bpf_fir)

add_executable(test_decim4 test_decim4.c ${APP_DIR}/modem/decim4.c)
target_include_directories(test_decim4 PRIVATE ${APP_DIR}/modem ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_decim4 PRIVATE m)
add_test(NAME decim4 COMMAND test_decim4)

add_executable(test_autobaud test_autobaud.c sim.c ${APP_DIR}/modem/afsk_sine.c
               ${APP_DIR}/modem/afsk_mod.c ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c
               ${APP_DIR}/ax25/ax25_call.c ${APP_DIR}/modem/afsk_demod.c
               ${APP_DIR}/modem/fsk9600_demod.c ${APP_DIR}/modem/m17_fec.c
               ${APP_DIR}/modem/m17_bridge.c ${APP_DIR}/modem/m17_demod.c
               ${APP_DIR}/modem/decim4.c ${APP_DIR}/modem/modem_rx.c ${APP_DIR}/modem/bpf_fir.c
               ${APP_DIR}/modem/rs.c ${APP_DIR}/modem/fx25.c)
target_include_directories(test_autobaud PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_autobaud PRIVATE m)
add_test(NAME autobaud COMMAND test_autobaud)

# 300-baud test-file generator (not a ctest): gen300 -o out.wav -n <frames> -f <offset_hz> -s <sigma>
add_executable(gen300 gen300_main.c sim.c wav.c ${APP_DIR}/modem/afsk_sine.c
               ${APP_DIR}/modem/afsk_mod.c ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c)
target_include_directories(gen300 PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gen300 PRIVATE m)

add_executable(test_kiss test_kiss.c ${APP_DIR}/kiss/kiss.c)
target_include_directories(test_kiss PRIVATE ${APP_DIR}/kiss)
add_test(NAME kiss COMMAND test_kiss)

add_executable(test_frame_pool test_frame_pool.c ${APP_DIR}/rtos/frame_pool.c)
target_include_directories(test_frame_pool PRIVATE ${APP_DIR}/rtos ${APP_DIR}/kiss)
add_test(NAME frame_pool COMMAND test_frame_pool)

add_executable(test_kiss_link test_kiss_link.c ${APP_DIR}/kiss/kiss_link.c)
target_include_directories(test_kiss_link PRIVATE ${APP_DIR}/kiss)
add_test(NAME kiss_link COMMAND test_kiss_link)

add_executable(test_dac_conv test_dac_conv.c ${APP_DIR}/audio/dac_conv.c)
target_include_directories(test_dac_conv PRIVATE ${APP_DIR}/audio)
add_test(NAME dac_conv COMMAND test_dac_conv)

add_executable(test_csma test_csma.c ${APP_DIR}/mac/csma.c)
target_include_directories(test_csma PRIVATE ${APP_DIR}/mac)
add_test(NAME csma COMMAND test_csma)

add_executable(test_modem_tx test_modem_tx.c sim.c ${APP_DIR}/modem/afsk_sine.c
               ${APP_DIR}/modem/afsk_mod.c ${APP_DIR}/modem/fsk9600_mod.c
               ${APP_DIR}/modem/m17_fec.c ${APP_DIR}/modem/m17_bridge.c
               ${APP_DIR}/modem/m17_mod.c ${APP_DIR}/modem/m17_demod.c
               ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c ${APP_DIR}/ax25/ax25_call.c
               ${APP_DIR}/modem/afsk_demod.c ${APP_DIR}/modem/fsk9600_demod.c
               ${APP_DIR}/modem/decim4.c ${APP_DIR}/modem/modem_rx.c ${APP_DIR}/modem/bpf_fir.c
               ${APP_DIR}/modem/rs.c ${APP_DIR}/modem/fx25.c
               ${APP_DIR}/modem/modem_tx.c ${APP_DIR}/mac/csma.c)
target_include_directories(test_modem_tx PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${APP_DIR}/kiss
                           ${APP_DIR}/mac ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_modem_tx PRIVATE m)
add_test(NAME modem_tx COMMAND test_modem_tx)

add_executable(test_tnc_settings test_tnc_settings.c ${APP_DIR}/kiss/tnc_settings.c
               ${APP_DIR}/kiss/kiss.c ${APP_DIR}/ax25/crc16.c ${APP_DIR}/ax25/ax25_call.c)
target_include_directories(test_tnc_settings PRIVATE ${APP_DIR}/kiss ${APP_DIR}/ax25)
add_test(NAME tnc_settings COMMAND test_tnc_settings)

add_executable(test_settings_log test_settings_log.c ${APP_DIR}/kiss/settings_log.c
               ${APP_DIR}/kiss/tnc_settings.c ${APP_DIR}/kiss/kiss.c ${APP_DIR}/ax25/crc16.c ${APP_DIR}/ax25/ax25_call.c)
target_include_directories(test_settings_log PRIVATE ${APP_DIR}/kiss ${APP_DIR}/ax25)
add_test(NAME settings_log COMMAND test_settings_log)

add_executable(test_kiss_reply test_kiss_reply.c ${APP_DIR}/kiss/kiss_reply.c ${APP_DIR}/kiss/kiss.c)
target_include_directories(test_kiss_reply PRIVATE ${APP_DIR}/kiss)
add_test(NAME kiss_reply COMMAND test_kiss_reply)

add_executable(test_kiss_hw test_kiss_hw.c ${APP_DIR}/kiss/kiss_hw.c ${APP_DIR}/kiss/kiss_reply.c
               ${APP_DIR}/kiss/tnc_settings.c ${APP_DIR}/kiss/kiss.c ${APP_DIR}/ax25/crc16.c ${APP_DIR}/ax25/ax25_call.c)
target_include_directories(test_kiss_hw PRIVATE ${APP_DIR}/kiss ${APP_DIR}/ax25)
add_test(NAME kiss_hw COMMAND test_kiss_hw)

add_executable(test_tnc_stats test_tnc_stats.c ${APP_DIR}/kiss/tnc_stats.c ${APP_DIR}/diag/diag.c)
target_include_directories(test_tnc_stats PRIVATE ${APP_DIR}/kiss ${APP_DIR}/rtos ${APP_DIR}/modem
                           ${APP_DIR}/mac ${APP_DIR}/ax25 ${APP_DIR}/diag)
add_test(NAME tnc_stats COMMAND test_tnc_stats)

add_executable(test_level_meter test_level_meter.c ${APP_DIR}/audio/level_meter.c)
target_include_directories(test_level_meter PRIVATE ${APP_DIR}/audio)
add_test(NAME level_meter COMMAND test_level_meter)

add_executable(test_auto_gain test_auto_gain.c ${APP_DIR}/audio/auto_gain.c)
target_include_directories(test_auto_gain PRIVATE ${APP_DIR}/audio)
add_test(NAME auto_gain COMMAND test_auto_gain)

add_executable(test_twist_meter test_twist_meter.c ${APP_DIR}/audio/twist_meter.c)
target_include_directories(test_twist_meter PRIVATE ${APP_DIR}/audio)
target_link_libraries(test_twist_meter PRIVATE m)
add_test(NAME twist_meter COMMAND test_twist_meter)

add_executable(test_rx_meter test_rx_meter.c ${APP_DIR}/audio/rx_meter.c)
target_include_directories(test_rx_meter PRIVATE ${APP_DIR}/audio)
add_test(NAME rx_meter COMMAND test_rx_meter)

add_executable(test_heartbeat test_heartbeat.c ${APP_DIR}/ui/heartbeat.c)
target_include_directories(test_heartbeat PRIVATE ${APP_DIR}/ui)
add_test(NAME heartbeat COMMAND test_heartbeat)

add_executable(test_button test_button.c ${APP_DIR}/ui/button.c)
target_include_directories(test_button PRIVATE ${APP_DIR}/ui)
add_test(NAME button COMMAND test_button)

add_executable(test_loopback test_loopback.c sim.c ${APP_DIR}/modem/afsk_sine.c
               ${APP_DIR}/modem/afsk_mod.c ${APP_DIR}/modem/fsk9600_mod.c
               ${APP_DIR}/modem/m17_fec.c ${APP_DIR}/modem/m17_bridge.c
               ${APP_DIR}/modem/m17_mod.c ${APP_DIR}/modem/m17_demod.c
               ${APP_DIR}/modem/hdlc.c ${APP_DIR}/ax25/crc16.c ${APP_DIR}/ax25/ax25_call.c
               ${APP_DIR}/modem/afsk_demod.c ${APP_DIR}/modem/fsk9600_demod.c
               ${APP_DIR}/modem/decim4.c ${APP_DIR}/modem/modem_rx.c ${APP_DIR}/modem/bpf_fir.c
               ${APP_DIR}/modem/rs.c ${APP_DIR}/modem/fx25.c
               ${APP_DIR}/modem/modem_tx.c ${APP_DIR}/mac/csma.c ${APP_DIR}/modem/loopback.c)
target_include_directories(test_loopback PRIVATE ${APP_DIR}/modem ${APP_DIR}/ax25 ${APP_DIR}/kiss
                           ${APP_DIR}/mac ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_loopback PRIVATE m)
add_test(NAME loopback COMMAND test_loopback)

add_executable(test_app_image test_app_image.c ${APP_DIR}/boot/app_image.c)
target_include_directories(test_app_image PRIVATE ${APP_DIR}/boot)
add_test(NAME app_image COMMAND test_app_image)

add_executable(test_boot_handoff test_boot_handoff.c ${APP_DIR}/boot/boot_handoff.c)
target_include_directories(test_boot_handoff PRIVATE ${APP_DIR}/boot)
add_test(NAME boot_handoff COMMAND test_boot_handoff)

add_executable(test_boot_proto test_boot_proto.c ${APP_DIR}/boot/boot_proto.c ${APP_DIR}/ax25/crc16.c)
target_include_directories(test_boot_proto PRIVATE ${APP_DIR}/boot ${APP_DIR}/ax25)
add_test(NAME boot_proto COMMAND test_boot_proto)

add_executable(test_boot_server test_boot_server.c ${APP_DIR}/boot/boot_server.c
               ${APP_DIR}/boot/boot_proto.c ${APP_DIR}/boot/app_image.c ${APP_DIR}/ax25/crc16.c)
target_include_directories(test_boot_server PRIVATE ${APP_DIR}/boot ${APP_DIR}/ax25)
add_test(NAME boot_server COMMAND test_boot_server)

# Word-wise memset/memcpy of the application, built under the prefix mf_ (the host keeps its own).
add_executable(test_mem_fast test_mem_fast.c ${APP_DIR}/lib/mem_fast.c)
target_include_directories(test_mem_fast PRIVATE ${APP_DIR}/lib ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(test_mem_fast PRIVATE MEM_FAST_PREFIX=mf_)
add_test(NAME mem_fast COMMAND test_mem_fast)

add_executable(test_bm78_ctrl test_bm78_ctrl.c ${APP_DIR}/bt/bm78_ctrl.c)
target_include_directories(test_bm78_ctrl PRIVATE ${APP_DIR}/bt)
add_test(NAME bm78_ctrl COMMAND test_bm78_ctrl)
