##
## OpenRTX - Modular Open Source Radio Firmware
##
project('OpenRTX', ['c', 'cpp'],
  version : '0.5.0',
  default_options : ['warning_level=3', 'b_staticpic=false'])

##
## Optional defines, common to all souces (e.g. to enable debugging)
##

openrtx_def = {}

##
## UI font configuration, only one uncommented at a time
##

openrtx_def += {'FONT_UBUNTU_REGULAR': ''}
# openrtx_def += {'FONT_FREE_SANS': ''}

##
## Firmware configuration parameters
##

#openrtx_def += {}


##
## ----------------- Platform-independent source files -------------------------
##

##
## OpenRTX core sources
##

openrtx_src = ['openrtx/src/core/state.c',
               'openrtx/src/core/threads.c',
               'openrtx/src/core/battery.c',
               'openrtx/src/core/graphics.c',
               'openrtx/src/core/input.c',
               'openrtx/src/core/utils.c',
               'openrtx/src/core/queue.c',
               'openrtx/src/core/chan.c',
               'openrtx/src/core/gps.c',
               'openrtx/src/core/dsp.cpp',
               'openrtx/src/core/cps.c',
               'openrtx/src/core/crc.c',
               'openrtx/src/core/datetime.c',
               'openrtx/src/core/openrtx.c',
               'openrtx/src/core/audio_codec.c',
               'openrtx/src/core/codec2_mem.c',
               'openrtx/src/core/audio_stream.c',
               'openrtx/src/core/audio_path.cpp',
               'openrtx/src/core/data_conversion.c',
               'openrtx/src/core/memory_profiling.cpp',
               'openrtx/src/core/voicePrompts.c',
               'openrtx/src/core/voicePromptUtils.c',
               'openrtx/src/core/voicePromptData.S',
               'openrtx/src/core/nvmem_access.c',
               'openrtx/src/core/messages.c',
               'openrtx/src/core/data_slicer.c',
               'openrtx/src/core/vfo.c',
               'openrtx/src/core/bandplan.c',
               'openrtx/src/core/position.c',
               'openrtx/src/core/dtmf.c',
               'openrtx/src/core/devmem.c',
               'openrtx/src/core/nvm_ab.c',
               'openrtx/src/core/m17stations.c',
               'openrtx/src/core/lastheard.c',
               'openrtx/src/core/msgtemplates.c',
               'openrtx/src/core/settings.c',
               'openrtx/src/core/settings_table.c',
               'openrtx/src/rtx/rtx.cpp',
               'openrtx/src/rtx/OpMode_FM.cpp',
               'openrtx/src/rtx/OpMode_M17.cpp',
               'openrtx/src/protocols/M17/DSP.cpp',
               'openrtx/src/protocols/M17/Golay.cpp',
               'openrtx/src/protocols/M17/MetaText.cpp',
               'openrtx/src/protocols/M17/Callsign.cpp',
               'openrtx/src/protocols/M17/Modulator.cpp',
               'openrtx/src/protocols/M17/Demodulator.cpp',
               'openrtx/src/protocols/M17/FrameEncoder.cpp',
               'openrtx/src/protocols/M17/FrameDecoder.cpp',
               'openrtx/src/protocols/M17/LinkSetupFrame.cpp',
               'openrtx/src/protocols/M17/PacketDeframer.cpp',
               'openrtx/src/protocols/M17/PacketFramer.cpp',
               'openrtx/src/protocols/M17/SmsPacket.cpp',
               'openrtx/src/protocols/M17/MessageSource.cpp']

openrtx_inc = ['openrtx/include', 'platform']

##
## OpenRTX UI sources
##

ui_src_default = ['openrtx/src/ui/default/ui.c',
                  'openrtx/src/ui/default/ui_main.c',
                  'openrtx/src/ui/default/ui_menu.c',
                  'openrtx/src/ui/default/ui_messages.c',
                  'openrtx/src/ui/default/ui_strings.c']

ui_src_module17 = ['openrtx/src/ui/module17/ui.c',
                   'openrtx/src/ui/module17/ui_main.c',
                   'openrtx/src/ui/module17/ui_menu.c']

##
## Selection of main entrypoint
##
if get_option('test') != ''
  main_src     = 'tests/platform/'+get_option('test')+'.c'
  openrtx_def += {'RUNNING_TESTSUITE' : ''}
else
  main_src     = 'openrtx/src/main.c'
endif

##
## External libraries
##

# minmea, a lightweight GPS NMEA 0183 parser library
openrtx_src += ['lib/minmea/minmea.c']
openrtx_inc += ['lib/minmea/include']

# QRCode, QR Code generation library
openrtx_src += ['lib/QRCode/qrcode.c']
openrtx_inc += ['lib/QRCode/include']

# QDEC, a very simple, header only, quadrature decoding library
openrtx_inc += ['lib/qdec/include']

# CODEC2, open source speech codec, compile from source on embedded
# Always download the subproject — the Zephyr/CMake build needs the source
# files at subprojects/codec2/src/*.c regardless of which library is used
# for linking. For native builds, prefer system libraries (pkg-config or
# find_library) so homebrew, Nix, and distro packages work. For cross
# builds (embedded), use the subproject build.
codec2_proj = subproject('codec2')
if not meson.is_cross_build()
  # Try pkg-config first (homebrew, Nix, and other pkg-config-based installs)
  codec2_dep = dependency('codec2', method: 'pkg-config', required: false)
  if not codec2_dep.found()
    # Fall back to compiler's built-in library search (libcodec2-dev on Debian/Ubuntu)
    cpp        = meson.get_compiler('cpp')
    codec2_dep = cpp.find_library('codec2', required: false)
  endif
  if not codec2_dep.found()
    codec2_dep = codec2_proj.get_variable('codec2_dep')
  endif
else
  codec2_dep = codec2_proj.get_variable('codec2_dep')
endif

# Catch2, C++ testing framework (only for native/linux builds)
if not meson.is_cross_build()
  catch2_dep = dependency('catch2-with-main', fallback: ['catch2', 'catch2_with_main_dep'])
else
  catch2_dep = disabler()
endif

# XPowersLib, library for x-powers power management series
xpowerslib_proj = subproject('XPowersLib')

##
## RTOS
##
subdir('lib/miosix-kernel')

##
## Version of the fork and git commit
##
# The fork has its own version line (DB2OE Edition, e.g. 1.0.0-beta.1), set by
# a git tag "v<version>" on the released commit. The project version above
# stays the upstream OpenRTX base and is not shown anywhere. Only tags from
# v1 on count, so upstream tags (v0.x) fetched into a clone are never taken
# for a fork version.
#
#  - GIT_SHA      short commit, "-dirty" for a modified tree
#  - FORK_VERSION "1.0.0-beta.1" on the tagged commit, "1.0.0-beta.1+3" three
#                 commits later, "" if no tag exists (test builds before the
#                 first beta)
#  - GIT_VERSION  shown in Info > Build: FORK_VERSION ("-dirty" for a modified
#                 tree), or GIT_SHA without tag
#  - GIT_COMMIT   8-character commit shown in Info > Commit, "-dirty" for a
#                 modified tree
#  - USB_VERSION  one word for the USB identification ("ORTX?"), always with
#                 the commit: "1.0.0-beta.1+1cb2c05", "1.0.0-beta.1+3.1cb2c05"
#
# safe.directory: the CI build runs as root inside a container on a checkout
# owned by another user, where git refuses to read the repository otherwise
# and the version came out empty. CI must check out with tags (fetch-depth 0).
git_cmd = ['git', '-c', 'safe.directory=' + meson.project_source_root()]

r = run_command(git_cmd + ['describe', '--always', '--dirty', '--abbrev=7',
                           '--exclude', '*'], check : false)
git_sha_str = r.stdout().strip()
if r.returncode() != 0 or git_sha_str == ''
  git_sha_str = 'unknown'
endif

fork_version_str = ''
r = run_command(git_cmd + ['describe', '--tags', '--abbrev=0', '--match', 'v[1-9]*'],
                check : false)
fork_tag = r.stdout().strip()
if r.returncode() == 0 and fork_tag != ''
  fork_version_str = fork_tag.substring(1)
  r = run_command(git_cmd + ['rev-list', '--count', fork_tag + '..HEAD'],
                  check : false)
  fork_ahead = r.stdout().strip()
  if r.returncode() == 0 and fork_ahead != '' and fork_ahead != '0'
    fork_version_str += '+' + fork_ahead
  endif
endif

if fork_version_str == ''
  git_version_str = git_sha_str
  usb_version_str = git_sha_str
else
  usb_version_str = fork_version_str + (fork_version_str.contains('+') ? '.' : '+') + git_sha_str
  # A modified tree stays visible in Info > Build, as before
  git_version_str = fork_version_str
  if git_sha_str.endswith('-dirty')
    git_version_str += '-dirty'
  endif
endif

# Full 8-character commit for its own row in Info > Commit
r = run_command(git_cmd + ['rev-parse', '--short=8', 'HEAD'], check : false)
git_commit_str = r.stdout().strip()
if r.returncode() != 0 or git_commit_str == ''
  git_commit_str = 'unknown'
elif git_sha_str.endswith('-dirty')
  git_commit_str += '-dirty'
endif

message('Fork version: ' + git_version_str + ' (USB: ' + usb_version_str
        + ', commit ' + git_commit_str + ')')
openrtx_def += {'GIT_VERSION':  '"' + git_version_str + '"',
                'GIT_SHA':      '"' + git_sha_str + '"',
                'FORK_VERSION': '"' + fork_version_str + '"',
                'USB_VERSION':  '"' + usb_version_str + '"',
                'GIT_COMMIT':   '"' + git_commit_str + '"'}

## Time of the built commit, German local time (CET/CEST), shown next to the
## version in Info > Build so test builds of the same day can be told apart.
## The test release title uses the same time. The POSIX TZ rule needs no time
## zone database in the build container.
r = run_command('git', '-c', 'safe.directory=' + meson.project_source_root(),
                'log', '-1', '--date=format-local:%d.%m. %H:%M', '--format=%cd',
                check : false, env : {'TZ': 'CET-1CEST,M3.5.0,M10.5.0/3'})
build_time_str = r.stdout().strip()
if r.returncode() != 0
  build_time_str = ''
endif
openrtx_def += {'BUILD_TIME': '"' + build_time_str + '"'}

##
## --------------------- Family-dependent source files -------------------------
##

##
## TYT MDx family
##

mdx_src = ['platform/drivers/NVM/W25Qx.c',
           'platform/drivers/NVM/nvmem_settings_MDx.c',
           'platform/drivers/NVM/nvmem_MDx.c',
           'platform/drivers/NVM/eeep.c',
           'platform/drivers/audio/audio_MDx.cpp',
           'platform/drivers/baseband/HR_Cx000.cpp',
           'platform/drivers/baseband/HR_C6000.cpp',
           'platform/drivers/tones/toneGenerator_MDx.cpp',
           'platform/drivers/SPI/spi_custom.c',
           'platform/drivers/SPI/spi_bitbang.c']

##
## GDx family: Radioddity GD-77 and Baofeng DM-1801
##

gdx_src = ['platform/targets/GDx/platform.c',
           'platform/targets/GDx/hwconfig.c',
           'platform/drivers/NVM/W25Qx.c',
           'platform/drivers/NVM/AT24Cx_GDx.c',
           'platform/drivers/NVM/nvmem_GDx.c',
           'platform/drivers/CPS/cps_io_native_GDx.c',
           'platform/drivers/ADC/ADC0_GDx.c',
           'platform/drivers/backlight/backlight_GDx.c',
           'platform/drivers/baseband/radio_GDx.cpp',
           'platform/drivers/baseband/HR_Cx000.cpp',
           'platform/drivers/baseband/HR_C6000.cpp',
           'platform/drivers/baseband/AT1846S_GDx.cpp',
           'platform/drivers/baseband/HR_C6000_GDx.cpp',
           'platform/drivers/display/UC1701_GDx.c',
           'platform/drivers/keyboard/keyboard_GDx.c',
           'platform/drivers/audio/audio_GDx.c',
           'platform/drivers/SPI/spi_custom.c',
           'platform/drivers/SPI/spi_bitbang.c',
           'platform/drivers/SPI/spi_mk22.c']

gdx_inc = ['platform/targets/GDx']

##
## --------------------- MCU-dependent source files ----------------------------
##

##
## STM32F405
##

stm32f405_src = ['platform/mcu/STM32F4xx/boot/startup.cpp',
                 'platform/mcu/STM32F4xx/boot/bsp.cpp',
                 'platform/mcu/STM32F4xx/boot/libc_integration.cpp',
                 'platform/mcu/STM32F4xx/drivers/usb/usb_bsp.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usb_core.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usb_dcd.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usb_dcd_int.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_desc.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_core.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_ioreq.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_req.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_usr.c',
                 'platform/mcu/STM32F4xx/drivers/usb_vcom.c',
                 'platform/mcu/STM32F4xx/drivers/delays.cpp',
                 'platform/mcu/STM32F4xx/drivers/rtc.c',
                 'platform/mcu/STM32F4xx/drivers/USART3.cpp',
                 'platform/mcu/STM32F4xx/drivers/flash.c',
                 'platform/mcu/STM32F4xx/drivers/rng.c',
                 'platform/mcu/STM32F4xx/drivers/rcc.c',
                 'platform/mcu/STM32F4xx/drivers/i2c_stm32.c',
                 'platform/drivers/ADC/adc_stm32f4.c',
                 'platform/drivers/SPI/spi_stm32f4.c',
                 'platform/drivers/GPIO/gpio_stm32.c',
                 'platform/drivers/NVM/flash_stm32f4.c',
                 'platform/drivers/audio/stm32_adc.cpp',
                 'platform/drivers/audio/stm32_pwm.cpp',
                 'platform/drivers/keyboard/cap1206.c',
                 'platform/mcu/CMSIS/Device/ST/STM32F4xx/Source/system_stm32f4xx.c']

stm32f405_inc = ['platform/mcu/CMSIS/Include',
                 'platform/mcu/CMSIS/Device/ST/STM32F4xx/Include',
                 'platform/mcu/STM32F4xx',
                 'platform/mcu/STM32F4xx/drivers',
                 'platform/mcu/STM32F4xx/drivers/usb']

stm32f405_def = {'STM32F405xx': '', 'HSE_VALUE':'8000000'}

stm32f405_src += miosix_cm4f_src
stm32f405_inc += miosix_cm4f_inc
stm32f405_def += miosix_cm4f_def

##
## MK22FN512
##

mk22fn512_src = ['platform/mcu/MK22FN512xxx12/boot/startup.cpp',
                 'platform/mcu/MK22FN512xxx12/boot/bsp.cpp',
                 'platform/mcu/MK22FN512xxx12/boot/libc_integration.cpp',
                 'platform/mcu/MK22FN512xxx12/drivers/delays.cpp',
                 'platform/mcu/MK22FN512xxx12/drivers/I2C0.c',
                 'platform/mcu/MK22FN512xxx12/drivers/rng.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_cdc_acm.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_ch9.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_dci.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_descriptor.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_khci.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_osa_bm.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb_vcom.c',
                 'platform/drivers/SPI/spi_mk22.c',
                 'platform/drivers/GPIO/gpio_mk22.c',
                 'platform/mcu/CMSIS/Device/NXP/MK22FN512xxx12/Source/system_MK22F51212.c']

mk22fn512_inc = ['platform/mcu/CMSIS/Include',
                 'platform/mcu/CMSIS/Device/NXP/MK22FN512xxx12/Include',
                 'platform/mcu/MK22FN512xxx12',
                 'platform/mcu/MK22FN512xxx12/drivers']

mk22fn512_def = {'MK22FN512xx': ''}

mk22fn512_src += miosix_cm4f_src
mk22fn512_inc += miosix_cm4f_inc
mk22fn512_def += miosix_cm4f_def

##
## STM32H743
##

stm32h743_src = ['platform/mcu/STM32H7xx/boot/startup.cpp',
                 'platform/mcu/STM32H7xx/boot/bsp.cpp',
                 'platform/mcu/STM32H7xx/boot/libc_integration.cpp',
                 'platform/mcu/STM32H7xx/drivers/rcc.cpp',
                 'platform/mcu/STM32H7xx/drivers/delays.cpp',
                 'platform/drivers/GPIO/gpio_stm32.c',
                 'platform/drivers/ADC/adc_stm32h7.c',
                 'platform/drivers/SPI/spi_stm32h7.c',
                 'platform/drivers/GPS/gps_stm32.cpp',
                 'platform/drivers/GPS/nmea_rbuf.c',
                 'platform/drivers/NVM/flash_stm32h7.c',
                 'platform/drivers/audio/stm32_dac.cpp',
                 'platform/drivers/audio/stm32_adc.cpp',
                 'platform/mcu/CMSIS/Device/ST/STM32H7xx/Source/system_stm32h7xx.c']

stm32h743_inc = ['platform/mcu/CMSIS/Include',
                 'platform/mcu/CMSIS/Device/ST/STM32H7xx/Include',
                 'platform/mcu/STM32H7xx',
                 'platform/mcu/STM32H7xx/drivers']

stm32h743_def = {'STM32H743xx': '', 'HSE_VALUE':'25000000'}

stm32h743_src += miosix_cm7_src
stm32h743_inc += miosix_cm7_inc
stm32h743_def += miosix_cm7_def

##
## AT32F423
##

at32f423_src = ['platform/mcu/AT32F423/boot/startup.cpp',
                'platform/mcu/AT32F423/boot/bsp.cpp',
                'platform/mcu/AT32F423/boot/libc_integration.cpp',
                'platform/mcu/AT32F423/drivers/delays.cpp',
                'platform/mcu/AT32F423/drivers/USART6.cpp',
                'platform/drivers/ADC/adc_at32.c',
                'platform/drivers/GPIO/gpio_at32f423.c',
                'platform/mcu/CMSIS/Device/Artery/AT32F423/Source/system_at32f423.c']

at32f423_inc = ['platform/mcu/AT32F423',
                'platform/mcu/AT32F423/drivers',
                'platform/mcu/CMSIS/Include',
                'platform/mcu/CMSIS/Device/Artery/AT32F423/Include']

at32f423_def = {'AT32F423CCT7':'', 'AT32F423xx':''}

at32f423_src += miosix_cm4f_src
at32f423_inc += miosix_cm4f_inc
at32f423_def += miosix_cm4f_def

##
## ----------------------- Platform specializations ----------------------------
##

##
## Linux
##
linux_src = ['platform/targets/linux/emulator/emulator.c',
             'platform/targets/linux/emulator/sdl_engine.c',
             'platform/drivers/display/display_libSDL.c',
             'platform/drivers/keyboard/keyboard_linux.c',
             'platform/drivers/NVM/nvmem_linux.c',
             'platform/drivers/GPS/gps_linux.c',
             'platform/mcu/x86_64/drivers/delays.c',
             'platform/mcu/x86_64/drivers/rng.cpp',
             'platform/drivers/baseband/radio_linux.cpp',
             'platform/drivers/audio/audio_linux.c',
             'platform/drivers/audio/file_source.c',
             'platform/drivers/audio/audio_sdl.cpp',
             'platform/targets/linux/platform.c',
             'platform/drivers/tones/toneGenerator_sdl.cpp',
             'platform/drivers/CPS/cps_io_libc.c',
             'platform/drivers/NVM/posix_file.c']

linux_inc = ['platform/targets/linux',
             'platform/targets/linux/emulator',
             'platform/drivers/audio',
             'platform/drivers/tones']

linux_def = {'PLATFORM_LINUX': '', 'VP_USE_FILESYSTEM':''}

sdl_dep     = dependency('SDL2',     required: false)
threads_dep = dependency('threads',  required: false)
linux_src  += openrtx_src
linux_inc  += openrtx_inc
linux_def  += openrtx_def
linux_def  += {'sniprintf':'snprintf', 'vsniprintf':'vsnprintf'}

#
# Standard UI
#
linux_default_src = linux_src + ui_src_default
linux_default_def = linux_def + {'CONFIG_SCREEN_WIDTH': '160', 'CONFIG_SCREEN_HEIGHT': '128', 'CONFIG_PIX_FMT_RGB565': '',
                                 'CONFIG_GPS': '', 'CONFIG_RTC': ''}
linux_small_def   = linux_def + {'CONFIG_SCREEN_WIDTH': '128', 'CONFIG_SCREEN_HEIGHT': '64', 'CONFIG_PIX_FMT_BW': '',
                                 'CONFIG_GPS': '', 'CONFIG_RTC': ''}

#
# Module17 UI
#
linux_mod17_src = linux_src + ui_src_module17
linux_mod17_def = linux_def + {'CONFIG_SCREEN_WIDTH': '128', 'CONFIG_SCREEN_HEIGHT': '64', 'CONFIG_PIX_FMT_BW': ''}

linux_c_args   = ['-ffunction-sections', '-fdata-sections', '-std=gnu17']
linux_cpp_args = ['-ffunction-sections', '-fdata-sections', '-std=c++14']
linux_l_args   = ['-lm', '-lreadline']

# MacOS Clang linker uses -deadstrip instead of --gc-sections
if build_machine.system() == 'darwin'
  linux_l_args += '-Wl,-dead_strip'
else
  linux_l_args += '-Wl,--gc-sections'
endif

# Add AddressSanitizer if required
if get_option('asan')
  linux_c_args   += '-fsanitize=address'
  linux_cpp_args += '-fsanitize=address'
  linux_l_args   += '-fsanitize=address'
endif

# Add Undefined Behaviour Sanitizer if required
if get_option('ubsan')
  linux_c_args   += '-fsanitize=undefined'
  linux_cpp_args += '-fsanitize=undefined'
  linux_l_args   += '-fsanitize=undefined'
endif


##
## TYT MD-3x0 family
##
md3x0_src = ['openrtx/src/core/backup.c',
             'openrtx/src/core/usb_test.c',
             'openrtx/src/core/usb_sms.c',
             'openrtx/src/core/xmodem.c',
             'platform/drivers/CPS/cps_io_native_MD3x0.c',
             'platform/drivers/CPS/cps_rtxc_flash.c',
             'platform/drivers/baseband/c5000_probe.cpp',
             'platform/drivers/baseband/SKY72310.c',
             'platform/drivers/baseband/radio_MD3x0.cpp',
             'platform/drivers/baseband/HR_C5000.cpp',
             'platform/drivers/baseband/HR_C5000_MDx.cpp',
             'platform/drivers/audio/C6000_symbols.cpp',
             'platform/drivers/audio/C6000_modem.cpp',
             'platform/drivers/audio/stm32_i2s.cpp',
             'platform/drivers/audio/rx_pair_MD3x0.cpp',
             'platform/drivers/audio/fm_tones_MD3x0.cpp',
             'openrtx/src/rtx/ctcss_rx.cpp',
             'openrtx/src/rtx/dtmf_rx.cpp',
             'platform/drivers/audio/C5000_speaker.cpp',
             'platform/drivers/keyboard/keyboard_MD3x.c',
             'platform/drivers/display/HX8353_MD3x.cpp',
             'platform/drivers/backlight/backlight_MDx.c',
             'platform/drivers/GPS/gps_stm32.cpp',
             'platform/drivers/GPS/nmea_rbuf.c',
             'platform/targets/MD-3x0/platform.c',
             'platform/targets/MD-3x0/hwconfig.c']

md3x0_inc = ['platform/targets/MD-3x0']
md3x0_def = {'PLATFORM_MD3x0': '', 'timegm': 'mktime'}

md3x0_src += openrtx_src + stm32f405_src + ui_src_default + mdx_src
md3x0_inc += openrtx_inc + stm32f405_inc
md3x0_def += openrtx_def + stm32f405_def

##
## TYT MD-UV380
##
mduv3x0_src = ['platform/drivers/CPS/cps_io_native_MDUV3x0.c',
               'platform/drivers/CPS/cps_rtxc_flash.c',
               'openrtx/src/core/backup.c',
               'openrtx/src/core/usb_test.c',
               'openrtx/src/core/usb_sms.c',
               'openrtx/src/core/xmodem.c',
               'platform/targets/MD-UV3x0/platform.c',
               'platform/targets/MD-UV3x0/hwconfig.c',
               'platform/drivers/GPS/gps_stm32.cpp',
               'platform/drivers/GPS/nmea_rbuf.c',
               'platform/drivers/keyboard/keyboard_MD3x.c',
               'platform/drivers/display/HX8353_MD3x.cpp',
               'platform/drivers/backlight/backlight_MDx.c',
               'platform/drivers/chSelector/chSelector_UV3x0.c',
               'platform/drivers/audio/Cx000_dac.cpp',
               'platform/drivers/audio/C6000_symbols.cpp',
               'platform/drivers/audio/C6000_fmcopy.cpp',
               'platform/drivers/audio/C6000_modem.cpp',
               'platform/drivers/audio/stm32_i2s.cpp',
               'platform/drivers/baseband/radio_UV3x0.cpp',
               'platform/drivers/baseband/AT1846S_UV3x0.cpp',
               'platform/drivers/baseband/HR_C6000_UV3x0.cpp']

mduv3x0_inc = ['platform/targets/MD-UV3x0']
mduv3x0_def =  {'PLATFORM_MDUV3x0': '', 'timegm': 'mktime'}

mduv3x0_src += openrtx_src + stm32f405_src + ui_src_default + mdx_src
mduv3x0_inc += openrtx_inc + stm32f405_inc
mduv3x0_def += openrtx_def + stm32f405_def

##
## TYT MD-9600
##
md9600_src = ['platform/targets/MD-9600/platform.c',
              'platform/targets/MD-9600/hwconfig.c',
              'platform/drivers/GPS/gps_stm32.cpp',
              'platform/drivers/GPS/nmea_rbuf.c',
              'platform/drivers/display/ST7567_MD9600.c',
              'platform/drivers/keyboard/keyboard_MD9600.c',
              'platform/drivers/backlight/backlight_MDx.c',
              'platform/drivers/chSelector/chSelector_MD9600.c',
              'platform/drivers/baseband/radio_MD9600.cpp',
              'platform/drivers/CPS/cps_io_native_MD9600.c']

md9600_inc = ['platform/targets/MD-9600']
md9600_def = {'PLATFORM_MD9600': ''}

md9600_src += openrtx_src + stm32f405_src + ui_src_default + mdx_src
md9600_inc += openrtx_inc + stm32f405_inc
md9600_def += openrtx_def + stm32f405_def

##
## Radioddity GD-77
##
gd77_src = []
gd77_inc = []
gd77_def = {'PLATFORM_GD77': ''}

gd77_src += openrtx_src + mk22fn512_src + ui_src_default + gdx_src
gd77_inc += openrtx_inc + mk22fn512_inc + gdx_inc
gd77_def += openrtx_def + mk22fn512_def

##
## Baofeng DM-1801
##
dm1801_src = []
dm1801_inc = []
dm1801_def = {'PLATFORM_DM1801': ''}

dm1801_src += openrtx_src + mk22fn512_src + ui_src_default + gdx_src
dm1801_inc += openrtx_inc + mk22fn512_inc + gdx_inc
dm1801_def += openrtx_def + mk22fn512_def

##
## Module 17
##
mod17_src = ['platform/drivers/audio/stm32_dac.cpp',
             'platform/targets/Module17/platform.c',
             'platform/drivers/display/display_Mod17.c',
             'platform/drivers/display/SH110x_Mod17.c',
             'platform/drivers/display/SSD1309_Mod17.c',
             'platform/drivers/keyboard/keyboard_Mod17.c',
             'platform/drivers/NVM/nvmem_Mod17.c',
             'platform/drivers/NVM/eeep.c',
             'platform/drivers/CPS/cps_io_native_Mod17.c',
             'platform/drivers/baseband/radio_Mod17.cpp',
             'platform/drivers/audio/audio_Mod17.c',
             'platform/drivers/audio/MAX9814_Mod17.cpp',
             'platform/drivers/baseband/MCP4551.c']

mod17_inc = ['platform/targets/Module17']
mod17_def = {'PLATFORM_MOD17': ''}

mod17_src += openrtx_src + stm32f405_src + ui_src_module17
mod17_inc += openrtx_inc + stm32f405_inc
mod17_def += openrtx_def + stm32f405_def

##
## Connect Systems CS70000
##
cs7000_src = ['platform/drivers/audio/stm32_dac.cpp',
              'platform/drivers/NVM/nvmem_CS7000.c',
             'platform/drivers/NVM/W25Qx.c',
             'platform/drivers/NVM/eeep.c',
             'platform/drivers/stubs/cps_io_stub.c',
             'platform/drivers/baseband/AK2365A.c',
             'platform/drivers/baseband/SKY72310.c',
             'platform/drivers/baseband/HR_C6000.cpp',
             'platform/drivers/baseband/HR_Cx000.cpp',
             'platform/drivers/baseband/HR_C6000_CS7000.cpp',
             'platform/drivers/baseband/radio_CS7000.cpp',
             'platform/drivers/keyboard/keyboard_CS7000.c',
             'platform/drivers/display/ST7735R_CS7000.c',
             'platform/drivers/backlight/backlight_CS7000.c',
             'platform/drivers/audio/Cx000_dac.cpp',
             'platform/drivers/audio/audio_CS7000.cpp',
             'platform/drivers/GPIO/gpio_shiftReg.c',
             'platform/drivers/SPI/spi_custom.c',
             'platform/drivers/SPI/spi_bitbang.c',
             'platform/drivers/GPS/gps_stm32.cpp',
             'platform/drivers/GPS/nmea_rbuf.c',
             'platform/targets/CS7000/hwconfig.c',
             'platform/targets/CS7000/platform.c']

cs7000_inc = ['platform/targets/CS7000']
cs7000_def = {'PLATFORM_CS7000': '', 'timegm': 'mktime'}

cs7000_src += openrtx_src + stm32f405_src + ui_src_default
cs7000_inc += openrtx_inc + stm32f405_inc
cs7000_def += openrtx_def + stm32f405_def

##
## Connect Systems CS70000-PLUS
##
cs7000p_src = ['platform/drivers/NVM/nvmem_CS7000.c',
               'platform/drivers/NVM/W25Qx.c',
               'platform/drivers/NVM/eeep.c',
               'platform/drivers/baseband/HR_C6000.cpp',
               'platform/drivers/baseband/HR_Cx000.cpp',
               'platform/drivers/baseband/HR_C6000_CS7000.cpp',
               'platform/drivers/baseband/radio_CS7000.cpp',
               'platform/drivers/baseband/AK2365A.c',
               'platform/drivers/baseband/SKY72310.c',
               'platform/drivers/audio/Cx000_dac.cpp',
               'platform/drivers/audio/audio_CS7000.cpp',
               'platform/drivers/stubs/cps_io_stub.c',
               'platform/drivers/display/ST7735R_CS7000.c',
               'platform/drivers/keyboard/keyboard_CS7000.c',
               'platform/drivers/backlight/backlight_CS7000.c',
               'platform/drivers/GPIO/gpio_shiftReg.c',
               'platform/drivers/SPI/spi_custom.c',
               'platform/drivers/SPI/spi_bitbang.c',
               'platform/targets/CS7000-PLUS/hwconfig.c',
               'platform/targets/CS7000-PLUS/platform.c']

cs7000p_inc = ['platform/targets/CS7000-PLUS']
cs7000p_def = {'PLATFORM_CS7000P': '', 'timegm': 'mktime'}

cs7000p_src += openrtx_src + stm32h743_src + miosix_cm7_src + ui_src_default
cs7000p_inc += openrtx_inc + stm32h743_inc + miosix_cm7_inc
cs7000p_def += openrtx_def + stm32h743_def + miosix_cm7_def

##
## Baofeng DM-1701
##
dm1701_src = ['openrtx/src/core/backup.c',
              'openrtx/src/core/usb_test.c',
              'openrtx/src/core/usb_sms.c',
              'openrtx/src/core/xmodem.c',
              'platform/targets/DM-1701/platform.c',
              'platform/targets/DM-1701/hwconfig.c',
              'platform/drivers/keyboard/keyboard_DM1701.c',
              'platform/drivers/CPS/cps_io_native_MDUV3x0.c',
              'platform/drivers/CPS/cps_rtxc_flash.c',
              'platform/drivers/display/HX8353_MD3x.cpp',
              'platform/drivers/backlight/backlight_MDx.c',
              'platform/drivers/chSelector/chSelector_UV3x0.c',
              'platform/drivers/audio/Cx000_dac.cpp',
              'platform/drivers/audio/C6000_symbols.cpp',
              'platform/drivers/audio/C6000_fmcopy.cpp',
              'platform/drivers/audio/C6000_modem.cpp',
              'platform/drivers/baseband/radio_UV3x0.cpp',
              'platform/drivers/baseband/AT1846S_UV3x0.cpp',
              'platform/drivers/baseband/HR_C6000_UV3x0.cpp']

dm1701_inc = ['platform/targets/DM-1701']
dm1701_def = {'PLATFORM_DM1701': '', 'timegm': 'mktime'}

dm1701_src += openrtx_src + stm32f405_src + ui_src_default + mdx_src
dm1701_inc += openrtx_inc + stm32f405_inc
dm1701_def += openrtx_def + stm32f405_def

##
## Radtel RT-4D
##

rt4d_src = ['platform/drivers/NVM/nvmem_rt4d.c',
            'platform/drivers/NVM/W25Qx.c',
            'platform/drivers/NVM/eeep.c',
            'platform/targets/RT-4D/platform.c',
            'platform/drivers/backlight/backlight_RT4D.c',
            'platform/drivers/stubs/audio_stub.c',
            'platform/drivers/CPS/cps_io_native_RT4D.c',
            'platform/drivers/display/display_rt4d.c',
            'platform/drivers/keyboard/keyboard_rt4d.c',
            'platform/drivers/stubs/radio_stub.c',
            'platform/drivers/SPI/spi_custom.c',
            'platform/drivers/SPI/spi_bitbang.c',
            'platform/targets/RT-4D/hwconfig.c']
rt4d_inc = ['platform/targets/RT-4D']
rt4d_def = {'PLATFORM_RT4D': ''}

rt4d_src += openrtx_src + at32f423_src + ui_src_default
rt4d_inc += openrtx_inc + at32f423_inc
rt4d_def += openrtx_def + at32f423_def

##
## -------------------------- Compilation arguments ----------------------------
##

linux_c_args         = linux_c_args
linux_cpp_args       = linux_cpp_args
linux_small_c_args   = linux_c_args
linux_small_cpp_args = linux_cpp_args
linux_mod17_c_args   = linux_c_args
linux_mod17_cpp_args = linux_cpp_args

foreach k, v : linux_default_def
  if v == ''
    linux_c_args   += '-D@0@'.format(k)
    linux_cpp_args += '-D@0@'.format(k)
  else
    linux_c_args   += '-D@0@=@1@'.format(k, v)
    linux_cpp_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

foreach k, v : linux_small_def
  if v == ''
    linux_small_c_args   += '-D@0@'.format(k)
    linux_small_cpp_args += '-D@0@'.format(k)
  else
    linux_small_c_args   += '-D@0@=@1@'.format(k, v)
    linux_small_cpp_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

foreach k, v : linux_mod17_def
  if v == ''
    linux_mod17_c_args   += '-D@0@'.format(k)
    linux_mod17_cpp_args += '-D@0@'.format(k)
  else
    linux_mod17_c_args   += '-D@0@=@1@'.format(k, v)
    linux_mod17_cpp_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

md3x0_args = []
foreach k, v : md3x0_def
  if v == ''
    md3x0_args += '-D@0@'.format(k)
  else
    md3x0_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

mduv3x0_args = []
foreach k, v : mduv3x0_def
  if v == ''
    mduv3x0_args += '-D@0@'.format(k)
  else
    mduv3x0_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

gd77_args = []
foreach k, v : gd77_def
  if v == ''
    gd77_args += '-D@0@'.format(k)
  else
    gd77_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

dm1801_args = []
foreach k, v : dm1801_def
  if v == ''
    dm1801_args += '-D@0@'.format(k)
  else
    dm1801_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

md9600_args = []
foreach k, v : md9600_def
  if v == ''
    md9600_args += '-D@0@'.format(k)
  else
    md9600_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

mod17_args = []
foreach k, v : mod17_def
  if v == ''
    mod17_args += '-D@0@'.format(k)
  else
    mod17_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

cs7000_args = []
foreach k, v : cs7000_def
  if v == ''
    cs7000_args += '-D@0@'.format(k)
  else
    cs7000_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

cs7000p_args = []
foreach k, v : cs7000p_def
  if v == ''
    cs7000p_args += '-D@0@'.format(k)
  else
    cs7000p_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

dm1701_args = []
foreach k, v : dm1701_def
  if v == ''
    dm1701_args += '-D@0@'.format(k)
  else
    dm1701_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

rt4d_args = []
foreach k, v : rt4d_def
  if v == ''
    rt4d_args += '-D@0@'.format(k)
  else
    rt4d_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

linux_opts = {
  'sources'            : linux_default_src,
  'include_directories': linux_inc,
  'dependencies'       : [sdl_dep, threads_dep, codec2_dep],
  'c_args'             : linux_c_args,
  'cpp_args'           : linux_cpp_args,
  'link_args'          : linux_l_args
}

linux_small_opts = {
    'sources'            : linux_default_src,
    'include_directories': linux_inc,
    'dependencies'       : [sdl_dep, threads_dep, codec2_dep],
    'c_args'             : linux_small_c_args,
    'cpp_args'           : linux_small_cpp_args,
    'link_args'          : linux_l_args
}

linux_mod17_opts = {
    'sources'            : linux_mod17_src,
    'include_directories': linux_inc,
    'dependencies'       : [sdl_dep, threads_dep, codec2_dep],
    'c_args'             : linux_mod17_c_args,
    'cpp_args'           : linux_mod17_cpp_args,
    'link_args'          : linux_l_args
}

md3x0_opts = {
  'sources'            : md3x0_src,
  'include_directories': md3x0_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : md3x0_args,
  'cpp_args'           : md3x0_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/linker_script_MDx.ld']
}

mduv3x0_opts = {
  'sources'            : mduv3x0_src,
  'include_directories': mduv3x0_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : mduv3x0_args,
  'cpp_args'           : mduv3x0_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/linker_script_MDx.ld']
}

gd77_opts = {
  'sources'            : gd77_src,
  'include_directories': gd77_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : gd77_args,
  'cpp_args'           : gd77_args,
  'link_args'          : ['-Wl,-T../platform/mcu/MK22FN512xxx12/linker_script.ld']
}

dm1801_opts = {
  'sources'            : dm1801_src,
  'include_directories': dm1801_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : dm1801_args,
  'cpp_args'           : dm1801_args,
  'link_args'          : ['-Wl,-T../platform/mcu/MK22FN512xxx12/linker_script.ld']
}

md9600_opts = {
  'sources'            : md9600_src,
  'include_directories': md9600_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : md9600_args,
  'cpp_args'           : md9600_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/linker_script_MDx.ld']
}

mod17_opts = {
  'sources'            : mod17_src,
  'include_directories': mod17_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : mod17_args,
  'cpp_args'           : mod17_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/linker_script_mod17.ld']
}

rt4d_opts = {
  'sources'            : rt4d_src,
  'include_directories': rt4d_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : rt4d_args,
  'cpp_args'           : rt4d_args,
  'link_args'          : ['-Wl,-T../platform/mcu/AT32F423/linker_script.ld',
                          '-Wl,--print-memory-usage'],
}

ttwrplus_opts = {
  'sources'            : ['CMakeLists.txt'],
  'include_directories': [],
  'dependencies'       : [codec2_dep],
  'c_args'             : [],
  'cpp_args'           : [],
  'link_args'          : [],
}

cs7000_opts = {
  'sources'            : cs7000_src,
  'include_directories': cs7000_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : cs7000_args,
  'cpp_args'           : cs7000_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/stm32_1m+192k_rom.ld']
}

cs7000p_opts = {
  'sources'            : cs7000p_src,
  'include_directories': cs7000p_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : cs7000p_args,
  'cpp_args'           : cs7000p_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32H7xx/linker_script_cs7000p.ld',
                          '-Wl,--print-memory-usage']
}

dm1701_opts = {
  'sources'            : dm1701_src,
  'include_directories': dm1701_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : dm1701_args,
  'cpp_args'           : dm1701_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/linker_script_MDx.ld']
}

##
## ---------------------------- Compilation targets ----------------------------
##

targets = [
  {
    'name'     : 'linux',
    'opts'     : linux_opts,
    'flashable': false,
    'cpu'      : 'linux'
  },
  {
    'name'     : 'linux_smallscreen',
    'opts'     : linux_small_opts,
    'flashable': false,
    'cpu'      : 'linux'
  },
  {
    'name'     : 'linux_mod17',
    'opts'     : linux_mod17_opts,
    'flashable': false,
    'cpu'      : 'linux'
  },
  {
    'name'     : 'md3x0',
    'opts'     : md3x0_opts,
    'flashable': true,
    'wrap'     : 'MD380',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'mduv3x0',
    'opts'     : mduv3x0_opts,
    'flashable': true,
    'wrap'     : 'UV3X0',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'gd77',
    'opts'     : gd77_opts,
    'flashable': true,
    'wrap'     : 'GD-77',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'dm1801',
    'opts'     : dm1801_opts,
    'flashable': true,
    'wrap'     : 'DM-1801',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'md9600',
    'opts'     : md9600_opts,
    'flashable': true,
    'wrap'     : 'MD9600',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'mod17',
    'opts'     : mod17_opts,
    'flashable': true,
    'wrap'     : ' ',
    'load_addr': ' ',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'rt4d',
    'opts'     : rt4d_opts,
    'flashable': true,
    'wrap'     : ' ',
    'load_addr': ' ',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'ttwrplus',
    'opts'     : ttwrplus_opts,
    'flashable': true,
    'wrap'     : ' ',
    'load_addr': ' ',
    'cpu'      : 'lx7'
  },
  {
    'name'     : 'cs7000',
    'opts'     : cs7000_opts,
    'flashable': true,
    'wrap'     : 'cs7000',
    'load_addr': '0x08000000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'cs7000p',
    'opts'     : cs7000p_opts,
    'flashable': true,
    'wrap'     : ' ',
    'load_addr': '0x08100000',
    'cpu'      : 'cm7'
  },
  {
    'name'     : 'dm1701',
    'opts'     : dm1701_opts,
    'flashable': true,
    'wrap'     : 'DM1701',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
]

radio_tool  = find_program('radio_tool')
bin2sgl     = find_program('scripts/bin2sgl.py',               required:false, disabler:true)
objcopy     = find_program('objcopy',                          required:false, disabler:true)
gd77_loader = find_program('scripts/gd-77_firmware_loader.py', required:false, disabler:true)
dfu_util    = find_program('dfu-util',                         required:false, disabler:true)
west        = find_program('west',                             required:false, disabler:true)
uf2conv     = find_program('scripts/uf2conv.py',               required:false, disabler:true)
dfu_convert = find_program('scripts/dfu-convert.py',           required:false, disabler:true)
cs7000_wrap = find_program('scripts/cs7000_wrap.py',           required:false, disabler:true)

cm4_targets = []
cm7_targets = []
linux_targets = []

foreach t : targets

  name = 'openrtx_'+t['name']

  # ttwrplus is a Zephyr target, we compile it using west and package it in uf2 format
  if name == 'openrtx_ttwrplus'

      if build_machine.system() == 'windows'

          txt = custom_target('Copy CMakeLists.txt',
                              input            : 'CMakeLists.txt',
                              output           : 'CMakeLists.txt',
                              command          : ['xcopy', '@INPUT@', '@OUTPUT@'],
                              install          : false,
                              build_by_default : true)
      else  # Unix-like OS that has cp

          txt = custom_target('Copy CMakeLists.txt',
                              input            : 'CMakeLists.txt',
                              output           : 'CMakeLists.txt',
                              command          : ['cp', '@INPUT@', '@OUTPUT@'],
                              install          : false,
                              build_by_default : true)
      endif


      bin = custom_target(name,
                          input   : txt,
                          output  : name+'_bin',
                          command : [west,
                                    'build',
                                    '-b', 'ttwrplus',
                                    '-d', '.', '..'])

      uf2 = custom_target(name+'_uf2',
                          input   : bin,
                          output  : name+'.uf2',
                          command : [uf2conv,
                                    'zephyr/zephyr.bin',
                                    '-c',
                                    '-f', 'ESP32S3',
                                    '-b', '0x0',
                                    '-o', '@OUTPUT@'])

      custom_target(name+'_flash',
                    input   : uf2,
                    output  : name+'_flash',
                    command : [uf2conv, '-D', '@INPUT@'])

  else

    target_opts = t['opts']
    exe = executable(name,
                     sources             : target_opts['sources'] + main_src,
                     include_directories : target_opts['include_directories'],
                     dependencies        : target_opts['dependencies'],
                     c_args              : target_opts['c_args'],
                     cpp_args            : target_opts['cpp_args'],
                     link_args           : target_opts['link_args'])
    if t['flashable']

      bin = custom_target(name+'_bin',
                          output  : name+'_bin',
                          input   : exe,
                          command : [objcopy, '-O', 'binary', '@INPUT@', '@OUTPUT@'])

      # Handle GD77 custom wrapping and flashing tools
      if name == 'openrtx_gd77' or name == 'openrtx_dm1801'

        wrap = custom_target(name+'_wrap',
                              output  : name+'_bin.sgl',
                              input   : bin,
                              command : [bin2sgl,
                                        '--in', '@INPUT@',
                                        '--out', '@OUTPUT@',
                                        '--mode', t['wrap']])

        custom_target(name+'_flash',
                      input   : wrap,
                      output  : name+'_flash',
                      command : [gd77_loader, '-f', '@INPUT@', '-m', t['wrap']])

      # Module17 uses dfu-tool for flashing
      elif name == 'openrtx_mod17'

        custom_target(name+'_flash',
                      input   : bin,
                      output  : name+'_flash',
                      command : [dfu_util,
                                 '-d', '0483:df11',
                                 '-a', '0',
                                 '-D', '@INPUT@',
                                 '-s', '0x08000000'])

      elif name == 'openrtx_cs7000' or name == 'openrtx_cs7000p'

        custom_target(name+'_dfu',
                      output  : name+'_dfu',
                      input   : bin,
                      command : [dfu_convert, '-b', t['load_addr']+':@INPUT@', '@OUTPUT@'])

        custom_target(name+'_wrap',
                      output  : name+'_wrap',
                      input   : bin,
                      command : [cs7000_wrap, '@INPUT@', '@OUTPUT@'])

        custom_target(name+'_flash',
                      input   : bin,
                      output  : name+'_flash',
                      command : [dfu_util,
                                 '-d', '0483:df11',
                                 '-a', '0',
                                 '-D', '@INPUT@',
                                 '-s', t['load_addr']])
      else

        wrap = custom_target(name+'_wrap',
                             output  : name+'_wrap',
                             input   : bin,
                             command : [radio_tool,
                                        '--wrap',
                                        '-o', '@OUTPUT@',
                                        '-r', t['wrap'],
                                        '-s', t['load_addr']+':@INPUT@'])

        custom_target(name+'_flash',
                      input   : wrap,
                      output  : name+'_flash',
                      command : [radio_tool, '-d', '0', '-f', '-i', '@INPUT@'])

      endif

    endif

    if t['cpu'] == 'cm4'
      cm4_targets += exe
    elif t['cpu'] == 'cm7'
      cm7_targets += exe
    elif t['cpu'] == 'linux'
      linux_targets += exe
    endif

  endif
endforeach

cm4 = alias_target('cm4', cm4_targets)
cm7 = alias_target('cm7', cm7_targets)
linux = alias_target('linux', linux_targets)

##
## ----------------------------------- Unit Tests ------------------------------
##

unit_test_opts = {'c_args'             : linux_c_args,
                  'cpp_args'           : linux_cpp_args,
                  'include_directories': linux_inc,
                  'dependencies'       : [sdl_dep, threads_dep, codec2_dep, catch2_dep],
                  'link_args'          : linux_l_args}

unit_test_src = linux_src + ui_src_default

m17_golay_test = executable('m17_golay_test',
                            sources : unit_test_src + ['tests/unit/M17_golay.cpp'],
                            kwargs  : unit_test_opts)

m17_viterbi_test = executable('m17_viterbi_test',
                               sources : unit_test_src + ['tests/unit/M17_viterbi.cpp'],
                               kwargs  : unit_test_opts)

m17_callsign_test = executable('m17_callsign_test',
                      sources : unit_test_src + ['tests/unit/M17_callsign.cpp'],
                      kwargs  : unit_test_opts)

m17_metatext_test = executable('m17_metatext_test',
                      sources : unit_test_src + ['tests/unit/M17_metatext.cpp'],
                      kwargs  : unit_test_opts)
                 
# Test signals shared by the M17 tests (tests/platform/M17Signal.hpp)
m17_signal_src = ['tests/platform/NoisyChannel.cpp', 'tests/platform/M17Signal.cpp']
m17_signal_inc = linux_inc + ['tests/platform']

m17_demodulator_test = executable('m17_demodulator_test',
                            sources: unit_test_src + m17_signal_src + ['tests/unit/M17_demodulator.cpp'],
                            kwargs: unit_test_opts + {'include_directories' : m17_signal_inc})

m17_rrc_test = executable('m17_rrc_test',
                          sources: unit_test_src + ['tests/unit/M17_rrc.cpp'],
                          kwargs: unit_test_opts)

cps_test = executable('cps_test',
                      sources : unit_test_src + ['tests/unit/cps.cpp'],
                      kwargs  : unit_test_opts)

bandplan_test = executable('bandplan_test',
                           sources : unit_test_src + ['tests/unit/bandplan.cpp'],
                           kwargs  : unit_test_opts)

position_test = executable('position_test',
                           sources : unit_test_src + ['tests/unit/position.cpp'],
                           kwargs  : unit_test_opts)

m17_gnss_test = executable('m17_gnss_test',
                           sources : unit_test_src + ['tests/unit/M17_gnss.cpp'],
                           kwargs  : unit_test_opts)

dtmf_test = executable('dtmf_test',
                       sources : unit_test_src + ['tests/unit/dtmf.cpp'],
                       kwargs  : unit_test_opts)

linux_inputStream_test = executable('linux_inputStream_test',
                                    sources : unit_test_src + ['tests/unit/linux_inputStream_test.cpp'],
                                    kwargs  : unit_test_opts)

minmea_conversion_test = executable('minmea_conversion_test',
                                     sources : unit_test_src + ['tests/unit/convert_minmea_coord.cpp'],
                                     kwargs  : unit_test_opts)

ui_check_standby_test = executable('ui_check_standby_test',
                                    sources : unit_test_src + ['tests/unit/ui_check_standby.cpp'],
                                    kwargs  : unit_test_opts)

ui_macro_keys_test = executable('ui_macro_keys_test',
                                sources : unit_test_src + ['tests/unit/ui_macro_keys.cpp'],
                                kwargs  : unit_test_opts)

ui_m17_reflector_dest_test = executable('ui_m17_reflector_dest_test',
                                        sources : unit_test_src + ['tests/unit/ui_m17_reflector_dest.cpp'],
                                        kwargs  : unit_test_opts)

ui_menu_hidden_test = executable('ui_menu_hidden_test',
                                 sources : unit_test_src + ['tests/unit/ui_menu_hidden.cpp'],
                                 kwargs  : unit_test_opts)

ui_last_heard_test = executable('ui_last_heard_test',
                                sources : unit_test_src + ['tests/unit/ui_last_heard.cpp'],
                                kwargs  : unit_test_opts)

# With the mic gain defaults of the MD-UV3x0
ui_mic_default_test = executable('ui_mic_default_test',
                                 sources : unit_test_src + ['tests/unit/ui_mic_default.cpp'],
                                 kwargs  : unit_test_opts + {
                                   'c_args'   : linux_c_args + ['-DCONFIG_MIC_GAIN=32', '-DCONFIG_DTMF',
                                                                  '-DFM_MIC_ATT_NFM_DEFAULT=4', '-DFM_MIC_ATT_FM_DEFAULT=3'],
                                   'cpp_args' : linux_cpp_args + ['-DCONFIG_MIC_GAIN=32', '-DCONFIG_DTMF',
                                                                  '-DFM_MIC_ATT_NFM_DEFAULT=4', '-DFM_MIC_ATT_FM_DEFAULT=3']})

# The same for a radio that lacks everything the menus can hide
ui_menu_none_defs = ['-DCONFIG_NO_HW_VERSION', '-DCONFIG_NO_LED',
                     '-DCONFIG_NO_VOICE_OUTPUT', '-DCONFIG_NO_CTCSS_RX',
                     '-DCONFIG_NO_CODEPLUG']
ui_menu_hidden_none_test = executable('ui_menu_hidden_none_test',
                                      sources : unit_test_src + ['tests/unit/ui_menu_hidden.cpp'],
                                      kwargs  : unit_test_opts + {
                                        'c_args'   : linux_c_args + ui_menu_none_defs,
                                        'cpp_args' : linux_cpp_args + ui_menu_none_defs})

# Table of the settings, with the functions of the MD-UV3x0 and of the MD-3x0
settings_table_src = ['openrtx/src/core/settings_table.c', 'openrtx/src/core/dtmf.c',
                      'tests/unit/settings_table.cpp']
settings_table_defs = ['-DCONFIG_DTMF', '-DCONFIG_CTCSS_TAIL',
                       '-DCONFIG_FM_PREEMPH_ONE_STAGE',
                       '-DCONFIG_REF_TRIM', '-DREF_TRIM_MAX=383',
                       '-DCONFIG_M17_CHIP_MODEM', '-DCONFIG_M17_CHIP_MIC',
                       '-DM17_CHIP_MIC_LEVEL_DB=32']
settings_table_uv3x0_defs = settings_table_defs + [
                       '-DCONFIG_M17_TX_EQ', '-DM17_TX_EQ_DEFAULT=1',
                       '-DCONFIG_M17_DC_TRIM', '-DM17_DC_TRIM_DEFAULT=0',
                       '-DCONFIG_RX_TRIM',
                       '-DFM_MIC_ATT_NFM_MIN=(-5)', '-DFM_MIC_ATT_FM_MIN=(-3)']
settings_table_md3x0_defs = settings_table_defs + [
                       '-DTEST_MD3X0', '-DCONFIG_DTMF_SETTINGS_LAST',
                       '-DCONFIG_NO_FM_DEEMPH_SWITCH', '-DCONFIG_NO_FM_MIC_AGC',
                       '-DFM_MIC_ATT_NFM_MIN=3']
settings_table_uv3x0_test = executable('settings_table_uv3x0_test',
                                       sources : settings_table_src,
                                       kwargs  : unit_test_opts + {
                                         'c_args'   : linux_c_args + settings_table_uv3x0_defs,
                                         'cpp_args' : linux_cpp_args + settings_table_uv3x0_defs})
settings_table_md3x0_test = executable('settings_table_md3x0_test',
                                       sources : settings_table_src,
                                       kwargs  : unit_test_opts + {
                                         'c_args'   : linux_c_args + settings_table_md3x0_defs,
                                         'cpp_args' : linux_cpp_args + settings_table_md3x0_defs})

# With the lowest mic attenuation of the MD-3x0
ui_mic_gain_max_defs = ['-DCONFIG_DTMF', '-DFM_MIC_ATT_NFM_MIN=3',
                        '-DFM_MIC_ATT_NFM_DEFAULT=4', '-DFM_MIC_ATT_FM_DEFAULT=3']
ui_mic_gain_max_test = executable('ui_mic_gain_max_test',
                                  sources : unit_test_src + ['tests/unit/ui_mic_gain_max.cpp'],
                                  kwargs  : unit_test_opts + {
                                    'c_args'   : linux_c_args + ui_mic_gain_max_defs,
                                    'cpp_args' : linux_cpp_args + ui_mic_gain_max_defs})

# With the FM mic gains of the MD-UV3x0
ui_mic_gain_boost_defs = ['-DCONFIG_DTMF', '-DFM_MIC_ATT_NFM_MIN=-5',
                          '-DFM_MIC_ATT_FM_MIN=-3',
                          '-DFM_MIC_ATT_NFM_DEFAULT=1', '-DFM_MIC_ATT_FM_DEFAULT=3']
ui_mic_gain_boost_test = executable('ui_mic_gain_boost_test',
                                    sources : unit_test_src + ['tests/unit/ui_mic_gain_boost.cpp'],
                                    kwargs  : unit_test_opts + {
                                      'c_args'   : linux_c_args + ui_mic_gain_boost_defs,
                                      'cpp_args' : linux_cpp_args + ui_mic_gain_boost_defs})

# Way back through the menus and entries hidden with their function, with the FM
# settings of the MD-UV3x0
ui_menu_back_defs = ['-DCONFIG_DTMF', '-DCONFIG_CTCSS_TAIL',
                     '-DCONFIG_FM_PREEMPH_ONE_STAGE']
ui_menu_back_test = executable('ui_menu_back_test',
                               sources : unit_test_src + ['tests/unit/ui_menu_back.cpp'],
                               kwargs  : unit_test_opts + {
                                 'c_args'   : linux_c_args + ui_menu_back_defs,
                                 'cpp_args' : linux_cpp_args + ui_menu_back_defs})

devmem_test_defs = ['-DCONFIG_DEVMEM', '-DCONFIG_DEVMEM_ADDR=0xFA0000']

# "All channels" with a device memory: the test provides it and the codeplug
ui_all_channels_src = []
foreach src : unit_test_src
  if src not in ['openrtx/src/core/devmem.c',
                 'platform/drivers/CPS/cps_io_libc.c']
    ui_all_channels_src += src
  endif
endforeach
ui_all_channels_test = executable('ui_all_channels_test',
                                  sources : ui_all_channels_src + ['tests/unit/ui_all_channels.cpp'],
                                  kwargs  : unit_test_opts + {
                                    'c_args'   : linux_c_args + devmem_test_defs,
                                    'cpp_args' : linux_cpp_args + devmem_test_defs})

ui_messages_delete_test = executable('ui_messages_delete_test',
                                     sources : unit_test_src + ['tests/unit/ui_messages_delete.cpp'],
                                     kwargs  : unit_test_opts)

# The VFO in the NVM: the test provides the memory
vfo_store_test = executable('vfo_store_test',
                            sources : ['openrtx/src/core/vfo.c',
                                       'openrtx/src/core/data_slicer.c',
                                       'openrtx/src/core/crc.c',
                                       'tests/unit/vfo_store.cpp'],
                            kwargs  : unit_test_opts)

# Saving before a restart: the test provides the storage and the test mode
state_save_defs = ['-DCONFIG_USB_TEST']
state_save_test = executable('state_save_test',
                             sources : ['openrtx/src/core/state.c',
                                        'openrtx/src/core/crc.c',
                                        'tests/unit/state_save.cpp'],
                             kwargs  : unit_test_opts + {
                               'c_args'   : linux_c_args + state_save_defs,
                               'cpp_args' : linux_cpp_args + state_save_defs})

m17_packet_test = executable('m17_packet_test',
                              sources : unit_test_src + ['tests/unit/M17_packet.cpp'],
                              kwargs  : unit_test_opts)

m17_decoder_test = executable('m17_decoder_test',
                              sources : unit_test_src + ['tests/unit/M17_decoder.cpp'],
                              kwargs  : unit_test_opts)

m17_bert_test = executable('m17_bert_test',
                           sources : unit_test_src + ['tests/unit/M17_bert.cpp'],
                           kwargs  : unit_test_opts)

dsp_oversampling_test = executable('dsp_oversampling_test',
                                    sources : unit_test_src + ['tests/unit/dsp_oversampling.cpp'],
                                    kwargs  : unit_test_opts)

dsp_lowpass_test = executable('dsp_lowpass_test',
                              sources : unit_test_src + ['tests/unit/dsp_lowpass.cpp'],
                              kwargs  : unit_test_opts)

dsp_micfilter_test = executable('dsp_micfilter_test',
                                 sources : unit_test_src + ['tests/unit/dsp_micfilter.cpp'],
                                 kwargs  : unit_test_opts)

dsp_dcblock_test = executable('dsp_dcblock_test',
                              sources : unit_test_src + ['tests/unit/dsp_dcblock.cpp'],
                              kwargs  : unit_test_opts)

gfx_text_test = executable('gfx_text_test',
                            sources : unit_test_src + ['tests/unit/gfx_text.cpp'],
                            kwargs  : unit_test_opts)

slevel_test = executable('slevel_test',
                         sources : unit_test_src + ['tests/unit/slevel.cpp'],
                         kwargs  : unit_test_opts)

audio_codec_test = executable('audio_codec_test',
                              sources : unit_test_src + ['tests/unit/audio_codec.cpp'],
                              kwargs  : unit_test_opts)

# Baseband replay (tests/platform/M17Replay.hpp): a command line tool and a
# unit test replaying a committed recording through the same class. The test
# gets the asset directory as an absolute path so it does not depend on the
# directory it is run from.
m17_replay_src = ['tests/platform/M17Replay.cpp']
m17_replay_inc = linux_inc + ['tests/platform']
m17_replay_tool = executable('m17_replay_tool',
                             sources             : unit_test_src + m17_replay_src + ['tests/platform/m17_replay_tool.cpp'],
                             c_args              : linux_c_args,
                             cpp_args            : linux_cpp_args,
                             include_directories : m17_replay_inc,
                             dependencies        : [sdl_dep, threads_dep, codec2_dep],
                             link_args           : linux_l_args)

# Demo signal generator for the emulator (tests/platform/m17_demo_signal.cpp):
# writes M17 voice or SMS baseband to feed /tmp/baseband.raw
m17_demo_signal = executable('m17_demo_signal',
                             sources             : unit_test_src + m17_signal_src + ['tests/platform/m17_demo_signal.cpp'],
                             c_args              : linux_c_args,
                             cpp_args            : linux_cpp_args,
                             include_directories : m17_replay_inc,
                             dependencies        : [sdl_dep, threads_dep, codec2_dep],
                             link_args           : linux_l_args)

# Demo codeplug for the emulator (tests/platform/demo_codeplug.c)
demo_codeplug = executable('demo_codeplug',
                           sources             : unit_test_src + ['tests/platform/demo_codeplug.c'],
                           c_args              : linux_c_args,
                           cpp_args            : linux_cpp_args,
                           include_directories : linux_inc,
                           dependencies        : [sdl_dep, threads_dep, codec2_dep],
                           link_args           : linux_l_args)

m17_replay_test_opts = unit_test_opts + {'include_directories' : m17_replay_inc,
                                         'cpp_args' : linux_cpp_args +
      ['-DREPLAY_ASSET_DIR="' + meson.project_source_root() / 'tests/unit/assets' + '"']}
m17_replay_test = executable('m17_replay_test',
                             sources : unit_test_src + m17_replay_src + m17_signal_src + ['tests/unit/M17_replay.cpp'],
                             kwargs  : m17_replay_test_opts)

ringbuf_test = executable('ringbuf_test',
                          sources : ['tests/unit/ringbuf.cpp'],
                          kwargs  : unit_test_opts)

rtx_tx_disable_test = executable('rtx_tx_disable_test',
                                  sources : unit_test_src + ['tests/unit/rtx_tx_disable.cpp'],
                                  kwargs  : unit_test_opts)

rtx_rx_data_test = executable('rtx_rx_data_test',
                              sources : unit_test_src + ['tests/unit/rtx_rx_data.cpp'],
                              kwargs  : unit_test_opts)

m17_packet_disassembly_test = executable('m17_packet_disassembly_test',
                                         sources : unit_test_src + ['tests/unit/M17_packet_disassembly.cpp'],
                                         kwargs  : unit_test_opts)

m17_packet_framing_test = executable('m17_packet_framing_test',
                                     sources : unit_test_src + ['tests/unit/M17_packet_framing.cpp'],
                                     kwargs  : unit_test_opts)

m17_sms_packet_test = executable('m17_sms_packet_test',
                                  sources : unit_test_src + ['tests/unit/M17_sms_packet.cpp'],
                                  kwargs  : unit_test_opts)

m17_packet_opmode_test = executable('m17_packet_opmode_test',
                                     sources : unit_test_src + ['tests/unit/M17_packet_opmode.cpp'],
                                     kwargs  : unit_test_opts)

# Built without unit_test_src: the stub replaces the rtx_addPacketRx() and
# rtx_addPacketTx() definitions from rtx.cpp. The CONFIG_MESSAGES_* sizes are
# pinned so the size arithmetic in the tests holds whatever the defaults in
# messages.c or a target's overrides are.
messages_test_defs = ['-DCONFIG_MESSAGES_MAX_ENTRIES=32',
                      '-DCONFIG_MESSAGES_POOL_BYTES=3200',
                      '-DCONFIG_MESSAGES_MAX_SOURCES=2',
                      '-DCONFIG_MESSAGES_RX_SLOTS=1']
messages_test = executable('messages_test',
                           sources : ['openrtx/src/core/messages.c',
                                      'tests/unit/rtx_packet_stub.cpp',
                                      'tests/unit/messages.cpp'],
                           kwargs  : unit_test_opts + {
                             'c_args'   : linux_c_args + messages_test_defs,
                             'cpp_args' : linux_cpp_args + messages_test_defs})

# Inbox saved to a simulated SPI flash: the test provides nvm_read(),
# nvm_write(), nvm_erase() and getTick()
messages_store_test_defs = ['-DCONFIG_MESSAGES_STORE_ADDR=0xFA5000',
                            '-DCONFIG_MESSAGES_STORE_ADDR_B=0xFA7000']
messages_store_test = executable('messages_store_test',
                                 sources : ['openrtx/src/core/messages.c',
                                            'openrtx/src/core/nvm_ab.c',
                                            'openrtx/src/core/crc.c',
                                            'tests/unit/rtx_packet_stub.cpp',
                                            'tests/unit/messages_store.cpp'],
                                 kwargs  : unit_test_opts + {
                                   'c_args'   : linux_c_args + messages_store_test_defs,
                                   'cpp_args' : linux_cpp_args + messages_store_test_defs})

# Device memory and the two-copy store on a simulated SPI flash: the test
# provides nvm_read(), nvm_write() and nvm_erase()
devmem_test = executable('devmem_test',
                         sources : ['openrtx/src/core/devmem.c',
                                    'openrtx/src/core/nvm_ab.c',
                                    'openrtx/src/core/crc.c',
                                    'tests/unit/devmem.cpp'],
                         kwargs  : unit_test_opts + {
                           'c_args'   : linux_c_args + devmem_test_defs,
                           'cpp_args' : linux_cpp_args + devmem_test_defs})

# M17 Last Heard log on a simulated SPI flash: the test provides nvm_read(),
# nvm_write() and nvm_erase()
lastheard_test_defs = ['-DCONFIG_LASTHEARD_ADDR=0xFAA000']
lastheard_test = executable('lastheard_test',
                            sources : ['openrtx/src/core/lastheard.c',
                                       'openrtx/src/core/datetime.c',
                                       'openrtx/src/core/crc.c',
                                       'tests/unit/lastheard.cpp'],
                            kwargs  : unit_test_opts + {
                              'c_args'   : linux_c_args + lastheard_test_defs,
                              'cpp_args' : linux_cpp_args + lastheard_test_defs})

# Test mode for host tools over USB, with simulated time, PTT and RTX status
usb_test_defs = ['-DCONFIG_USB_TEST', '-DCONFIG_TX_PWR_SUB_1W',
                 '-DCONFIG_FM_TEST_SIGNALS', '-DCONFIG_FM_MIC_LEVEL',
                 '-DCONFIG_USB_BUS_EVENTS', '-DCONFIG_M17_CHIP_MODEM',
                 '-DCONFIG_M17_CHIP_MIC', '-DCONFIG_FM_LIMITER']
data_conversion_test = executable('data_conversion_test',
                                  sources : ['openrtx/src/core/data_conversion.c',
                                             'tests/unit/data_conversion.cpp'],
                                  kwargs  : unit_test_opts)

usb_test_test = executable('usb_test_test',
                           sources : ['openrtx/src/core/usb_test.c',
                                      'openrtx/src/core/memory_profiling.cpp',
                                      'tests/unit/usb_test.cpp'],
                           kwargs  : unit_test_opts + {
                             'c_args'   : linux_c_args + usb_test_defs,
                             'cpp_args' : linux_cpp_args + usb_test_defs})

# The same where the analog M17 paths are the default, as on the DM-1701
usb_test_analog_test = executable('usb_test_analog_test',
                                  sources : ['openrtx/src/core/usb_test.c',
                                             'openrtx/src/core/memory_profiling.cpp',
                                             'tests/unit/usb_test.cpp'],
                                  kwargs  : unit_test_opts + {
                                    'c_args'   : linux_c_args + usb_test_defs
                                                 + ['-DM17_CHIP_DEFAULT=0'],
                                    'cpp_args' : linux_cpp_args + usb_test_defs
                                                 + ['-DM17_CHIP_DEFAULT=0']})

ctcss_tail_rx_test = executable('ctcss_tail_rx_test',
                                sources : ['tests/unit/ctcss_tail_rx.cpp'],
                                kwargs  : unit_test_opts)

carrier_drop_test = executable('carrier_drop_test',
                               sources : ['tests/unit/carrier_drop.cpp'],
                               kwargs  : unit_test_opts)

# CTCSS detector for receivers that decode in software; ctcss_tone[] comes
# with unit_test_src
ctcss_rx_test = executable('ctcss_rx_test',
                           sources : unit_test_src + ['openrtx/src/rtx/ctcss_rx.cpp',
                                                      'tests/unit/ctcss_rx.cpp'],
                           kwargs  : unit_test_opts,
                          # Hours of signal: too slow with the debug build's -O0
                          override_options : ['optimization=2'])

# DTMF decoder for the same receivers
dtmf_rx_test = executable('dtmf_rx_test',
                          sources : ['openrtx/src/rtx/dtmf_rx.cpp',
                                     'tests/unit/dtmf_rx.cpp'],
                          kwargs  : unit_test_opts,
                          # Hours of signal: too slow with the debug build's -O0
                          override_options : ['optimization=2'])

usb_sms_test = executable('usb_sms_test',
                          sources : ['openrtx/src/core/usb_sms.c',
                                     'tests/unit/usb_sms.cpp'],
                          kwargs  : unit_test_opts + {
                            'c_args'   : linux_c_args + ['-DCONFIG_USB_SMS'],
                            'cpp_args' : linux_cpp_args + ['-DCONFIG_USB_SMS']})

m17_sms_test = executable('m17_sms_test',
                          sources : ['openrtx/src/core/messages.c',
                                     'tests/unit/rtx_packet_stub.cpp',
                                     'openrtx/src/protocols/M17/MessageSource.cpp',
                                     'openrtx/src/protocols/M17/SmsPacket.cpp',
                                     'tests/unit/m17_sms.cpp'],
                          kwargs  : unit_test_opts)

test('M17 Golay Unit Test',   m17_golay_test)
test('M17 Viterbi Unit Test', m17_viterbi_test)
test('M17 Demodulator Test',  m17_demodulator_test)
test('M17 RRC Test',          m17_rrc_test)
test('M17 Callsign Unit Test',          m17_callsign_test)
test('M17 Meta Text Unit Test',         m17_metatext_test)
test('Codeplug Test',         cps_test)
## test('Linux InputStream Test', linux_inputStream_test)
test('minmea conversion Test', minmea_conversion_test)
test('UI Check Standby Test', ui_check_standby_test)
test('UI Macro Keys Test', ui_macro_keys_test)
test('UI M17 Reflector Destination Test', ui_m17_reflector_dest_test)
test('M17 Packet Frame Test', m17_packet_test)
test('M17 Frame Decoder Test', m17_decoder_test)
test('M17 BERT Test', m17_bert_test)
test('DSP Oversampling Test', dsp_oversampling_test)
test('DSP Low Pass Decimator Test', dsp_lowpass_test)
test('DSP DC Block Test',    dsp_dcblock_test)
test('DSP Mic Filter Test',  dsp_micfilter_test)
test('GFX Text Test',        gfx_text_test)
test('S-Level Test', slevel_test)
test('Audio Codec Test',     audio_codec_test)
# 43 to 115 s in CI with coverage, depending on the runner
test('M17 Baseband Replay Test', m17_replay_test, timeout : 300)
test('Ring Buffer Test', ringbuf_test)
test('RTX TX Disable Test', rtx_tx_disable_test)
test('RTX Received Data Test', rtx_rx_data_test)
test('State Save Test', state_save_test)
test('VFO Store Test', vfo_store_test)
test('UI Menu Way Back Test', ui_menu_back_test)
test('UI All Channels Test', ui_all_channels_test)
test('UI Delete All Messages Test', ui_messages_delete_test)
test('M17 Packet Disassembly Test', m17_packet_disassembly_test)
test('M17 Packet Framing Test', m17_packet_framing_test)
test('UI Hidden Menu Entries Test', ui_menu_hidden_test)
test('UI Default Mic Values Test', ui_mic_default_test)
test('UI Hidden Menu Entries Test, nothing fitted', ui_menu_hidden_none_test)
test('UI Highest Mic Gain Test', ui_mic_gain_max_test)
test('UI Mic Gain Above 0 dB Test', ui_mic_gain_boost_test)
test('M17 SMS Packet Test', m17_sms_packet_test)
test('M17 Packet OpMode Test', m17_packet_opmode_test)
test('Messages Test', messages_test)
test('Messages Store Test', messages_store_test)
test('M17 SMS Source Test', m17_sms_test)
test('Band Plan Repeater Shift Test', bandplan_test)
test('Position Locator and Distance Test', position_test)
test('M17 GNSS Meta Data Test', m17_gnss_test)
test('DTMF Test', dtmf_test)
test('Settings Table Test, MD-UV3x0', settings_table_uv3x0_test)
test('Settings Table Test, MD-3x0', settings_table_md3x0_test)
test('Device Memory Power Loss Test', devmem_test)
test('M17 Last Heard Log Test', lastheard_test)
test('UI Last Heard Test', ui_last_heard_test)
test('USB Test Mode Test', usb_test_test)
test('USB Test Mode Test, M17 analog', usb_test_analog_test)
test('USB SMS Test', usb_sms_test)
test('CTCSS Tail RX Test', ctcss_tail_rx_test)
test('Carrier Drop Test', carrier_drop_test)
test('Data Conversion Test', data_conversion_test)
test('CTCSS RX Test', ctcss_rx_test, timeout : 300)
test('DTMF RX Test', dtmf_rx_test, timeout : 300)
