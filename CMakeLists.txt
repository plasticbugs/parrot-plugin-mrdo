# Mr. Do!: Universal's 1982 Mr. Do! arcade game on the ColecoVision, from your own copy of the ROMs.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/MRDO.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(mr_do C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever it's built: the compiler's
# __DATE__ and __TIME__ (the build date in the binary info) come from
# SOURCE_DATE_EPOCH, fixed here at the tested build's day, 2026-11-21.
set(BUILD_EPOCH 1795262400)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

set(S ${CMAKE_CURRENT_LIST_DIR}/src)
add_executable(mr_do ${S}/main.c ${S}/md.c ${S}/z80.c ${S}/mdcv.c ${S}/mdrun.c ${S}/mdsnd.c
                     ${S}/mdroms.c ${S}/mdcard.c ${S}/swzip.c ${PARROTCART_SDK}/midihello/vdp.c
                     ${PARROTCART_DIR}/lib/dips/dips.c ${PARROTCART_DIR}/lib/dips/dipscard.c)
parrotcart_frames(mr_do)           # a whole picture every TV frame: the frame kernel

# The board's state is many small statics: in a section each, every use
# would load its own address, so not. The card's code runs once, at the
# start: built for size.
set_source_files_properties(${S}/md.c ${S}/z80.c PROPERTIES COMPILE_OPTIONS "-fno-data-sections")
set_source_files_properties(${S}/mdcard.c ${S}/mdroms.c ${S}/swzip.c ${PARROTCART_SDK}/midihello/vdp.c
                            PROPERTIES COMPILE_OPTIONS "-Os")
# no trace hooks in the board; core 0's stack: all of scratch Y (4K); core
# 1's as it was (2K: scratch X also holds its bus loop)
target_compile_definitions(mr_do PRIVATE MD_NO_TRACE PICO_STACK_SIZE=0x1000 PICO_CORE1_STACK_SIZE=0x800
    PICO_PRINTF_SUPPORT_FLOAT=0 PICO_PRINTF_SUPPORT_EXPONENTIAL=0)
# The settings page (lib/dips): mrdo.dip is made by the menu (firmware 1.14,
# USES dips), and the plugin only writes into it. Making files (fsro's
# fs_create, 7.7 KB) would leave too little RAM free.
target_compile_definitions(mr_do PRIVATE DIPS_NO_CREATE)

# The features (docs/features.md): USB pads through a powered hub (the
# port a host), and the card, for the ROMs.
cvcart_features(mr_do PADS CARD)
# The USB code at -Os: with the USB pad fix (TinyUSB's RP2 host driver polls
# every interrupt endpoint in software, and the Xbox pads) the plugin no
# longer fit below the launch block at -O3. Only core 0 runs it.
file(GLOB_RECURSE usb_os ${PICO_TINYUSB_PATH}/src/*.c)
foreach(f cvpad.c swpro.c hidpad.c xinput.c cvusb.c)
    list(APPEND usb_os ${PARROTCART_SDK}/sdk/${f})
endforeach()
set_property(SOURCE ${usb_os} APPEND PROPERTY COMPILE_OPTIONS -Os)

# The plugin (docs/plugin-rules.md): the ID is ours for good; the version
# is the release's tag without its v. The cart shows CART-README.md.
cvcart_plugin(mr_do ID parrotcart.mrdo NAME "Mr. Do!" VERSION 0.1.7 BY "Parrot Cart"
              ICON src/icon.txt README CART-README.md FILE MRDO.CVP
              NEEDS /ARCADE/mrdo.zip USES dips)
