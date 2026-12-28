.DEFAULT_GOAL := test

CC ?= cc
HOST_BUILD_DIR ?= build/tests
RTC_STUB_SOURCE := tests/stubs/rtc.c
FATFS_UNICODE_SOURCE := libdragon/src/fatfs/ffunicode.c
FATFS_UNICODE_DEPS := $(FATFS_UNICODE_SOURCE) libdragon/src/fatfs/ff.h libdragon/src/fatfs/ffconf.h
HOST_FLAGS := -std=gnu11 -Wall -Wextra -Werror -g -Itests/stubs -Isrc -isystem src/libs/acutest
SANITIZE_FLAGS := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer

.PHONY: test test-sanitize
test: test-ed64-pro test-stream-file test-usb-comm
test-sanitize: test-ed64-pro-sanitize test-stream-file-sanitize test-usb-comm-sanitize

include tests/ed64_pro/host.mk

ROM_INFO_TEST := $(HOST_BUILD_DIR)/rom_info_test
ROM_INFO_SANITIZE := $(HOST_BUILD_DIR)/rom_info_test_sanitize
ROM_INFO_DEPS := tests/rom_info_test.c src/menu/rom_info.c src/menu/rom_info.h \
	src/menu/ini_parser.c src/menu/ini_parser.h src/menu/path.c src/menu/path.h \
	src/boot/cic.c src/boot/cic.h tests/stubs/libdragon.h tests/stubs/rdk.h src/libs/acutest/acutest.h \
	$(wildcard src/libs/miniz/*.h) src/libs/miniz_export.h tests/Makefile
ROM_INFO_FLAGS := -ffunction-sections -fdata-sections -Isrc/libs -Isrc/libs/miniz
ifeq ($(shell uname -s),Darwin)
ROM_INFO_LINK_FLAGS := -Wl,-dead_strip
else
ROM_INFO_LINK_FLAGS := -Wl,--gc-sections
endif

.PHONY: test-rom-info test-rom-info-sanitize
test-rom-info: $(ROM_INFO_TEST)
	$(ROM_INFO_TEST)

test-rom-info-sanitize: $(ROM_INFO_SANITIZE)
	$(ROM_INFO_SANITIZE)

$(ROM_INFO_TEST): $(ROM_INFO_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) $(ROM_INFO_FLAGS) -O2 tests/rom_info_test.c $(LDFLAGS) $(ROM_INFO_LINK_FLAGS) -o $@

$(ROM_INFO_SANITIZE): $(ROM_INFO_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) $(ROM_INFO_FLAGS) -O1 $(SANITIZE_FLAGS) tests/rom_info_test.c $(LDFLAGS) $(ROM_INFO_LINK_FLAGS) -o $@

STREAM_FILE_TEST := $(HOST_BUILD_DIR)/stream_file_test
STREAM_FILE_SANITIZE := $(HOST_BUILD_DIR)/stream_file_test_sanitize
STREAM_FILE_DEPS := tests/stream_file_test.c src/utils/stream_file.c src/utils/stream_file.h src/libs/acutest/acutest.h tests/Makefile

.PHONY: test-stream-file test-stream-file-sanitize
test-stream-file: $(STREAM_FILE_TEST)
	$(STREAM_FILE_TEST)

test-stream-file-sanitize: $(STREAM_FILE_SANITIZE)
	$(STREAM_FILE_SANITIZE)

$(STREAM_FILE_TEST): $(STREAM_FILE_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) -O2 tests/stream_file_test.c src/utils/stream_file.c $(LDFLAGS) -o $@

$(STREAM_FILE_SANITIZE): $(STREAM_FILE_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) -O1 $(SANITIZE_FLAGS) tests/stream_file_test.c src/utils/stream_file.c $(LDFLAGS) -o $@

USB_COMM_TEST := $(HOST_BUILD_DIR)/usb_comm_test
USB_COMM_SANITIZE := $(HOST_BUILD_DIR)/usb_comm_test_sanitize
USB_COMM_SOURCES := tests/usb_comm_test.c src/utils/stream_file.c src/menu/path.c
USB_COMM_DEPS := $(USB_COMM_SOURCES) src/menu/usb_comm.c src/menu/usb_comm.h src/menu/sound.h \
	src/menu/views/views.h src/menu/path.h src/utils/utils.h src/utils/stream_file.h \
	libdragon/src/fatfs/ff.h libdragon/src/fatfs/ffconf.h libdragon/include/usb.h src/libs/acutest/acutest.h tests/Makefile
# Use real SDK declarations before the generic host test stubs. The USB module
# already has unused menu arguments and mixed-width MIN comparisons.
USB_COMM_FLAGS := -Ilibdragon/src -Ilibdragon/include -Wno-unused-parameter -Wno-sign-compare

.PHONY: test-usb-comm test-usb-comm-sanitize
test-usb-comm: $(USB_COMM_TEST)
	$(USB_COMM_TEST)

test-usb-comm-sanitize: $(USB_COMM_SANITIZE)
	$(USB_COMM_SANITIZE)

$(USB_COMM_TEST): $(USB_COMM_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(USB_COMM_FLAGS) $(HOST_FLAGS) -O2 $(USB_COMM_SOURCES) $(LDFLAGS) -o $@

$(USB_COMM_SANITIZE): $(USB_COMM_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(USB_COMM_FLAGS) $(HOST_FLAGS) -O1 $(SANITIZE_FLAGS) $(USB_COMM_SOURCES) $(LDFLAGS) -o $@
