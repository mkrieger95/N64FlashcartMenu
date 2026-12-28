.DEFAULT_GOAL := test

CC ?= cc
HOST_BUILD_DIR ?= build/tests
RTC_STUB_SOURCE := tests/stubs/rtc.c
FATFS_UNICODE_SOURCE := libdragon/src/fatfs/ffunicode.c
FATFS_UNICODE_DEPS := $(FATFS_UNICODE_SOURCE) libdragon/src/fatfs/ff.h libdragon/src/fatfs/ffconf.h
HOST_FLAGS := -std=gnu11 -Wall -Wextra -Werror -g -Itests/stubs -Isrc -isystem src/libs/acutest
SANITIZE_FLAGS := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer

.PHONY: test test-sanitize
test: test-ed64-pro
test-sanitize: test-ed64-pro-sanitize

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

FS_INFO_TEST := $(HOST_BUILD_DIR)/filesystem_info_test
FS_INFO_SANITIZE := $(HOST_BUILD_DIR)/filesystem_info_test_sanitize
FS_INFO_DEPS := tests/filesystem_info_test.c src/utils/fs.c src/utils/fs.h \
	tests/stubs/fatfs/ff.h src/libs/acutest/acutest.h tests/Makefile

.PHONY: test-filesystem-info test-filesystem-info-sanitize
test: test-filesystem-info
test-sanitize: test-filesystem-info-sanitize

test-filesystem-info: $(FS_INFO_TEST)
	$(FS_INFO_TEST)

test-filesystem-info-sanitize: $(FS_INFO_SANITIZE)
	$(FS_INFO_SANITIZE)

$(FS_INFO_TEST): $(FS_INFO_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) $(ROM_INFO_FLAGS) -Wno-sign-compare -O2 tests/filesystem_info_test.c src/utils/fs.c $(LDFLAGS) $(ROM_INFO_LINK_FLAGS) -o $@

$(FS_INFO_SANITIZE): $(FS_INFO_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) $(ROM_INFO_FLAGS) -Wno-sign-compare -O1 $(SANITIZE_FLAGS) tests/filesystem_info_test.c src/utils/fs.c $(LDFLAGS) $(ROM_INFO_LINK_FLAGS) -o $@

HARDWARE_INFO_TEST := $(HOST_BUILD_DIR)/hardware_info_test
HARDWARE_INFO_SANITIZE := $(HOST_BUILD_DIR)/hardware_info_test_sanitize
HARDWARE_INFO_DEPS := tests/hardware_info_test.c src/utils/hardware_info.c src/utils/hardware_info.h src/libs/acutest/acutest.h tests/Makefile

.PHONY: test-hardware-info test-hardware-info-sanitize
test: test-hardware-info
test-sanitize: test-hardware-info-sanitize

test-hardware-info: $(HARDWARE_INFO_TEST)
	$(HARDWARE_INFO_TEST)

test-hardware-info-sanitize: $(HARDWARE_INFO_SANITIZE)
	$(HARDWARE_INFO_SANITIZE)

$(HARDWARE_INFO_TEST): $(HARDWARE_INFO_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) -O2 tests/hardware_info_test.c src/utils/hardware_info.c $(LDFLAGS) -o $@

$(HARDWARE_INFO_SANITIZE): $(HARDWARE_INFO_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) -O1 $(SANITIZE_FLAGS) tests/hardware_info_test.c src/utils/hardware_info.c $(LDFLAGS) -o $@
