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

DIRECTORY_READER_TEST := $(HOST_BUILD_DIR)/directory_reader_test
DIRECTORY_READER_SANITIZE := $(HOST_BUILD_DIR)/directory_reader_test_sanitize
DIRECTORY_READER_DEPS := tests/directory_reader_test.c src/utils/directory_reader.c src/utils/directory_reader.h \
	tests/directory_reader/stubs/dir.h tests/stubs/fatfs/ff.h src/libs/acutest/acutest.h tests/Makefile
DIRECTORY_READER_FLAGS := -Itests/directory_reader/stubs

.PHONY: test-directory-reader test-directory-reader-sanitize
test: test-directory-reader
test-sanitize: test-directory-reader-sanitize

test-directory-reader: $(DIRECTORY_READER_TEST)
	$(DIRECTORY_READER_TEST)

test-directory-reader-sanitize: $(DIRECTORY_READER_SANITIZE)
	$(DIRECTORY_READER_SANITIZE)

$(DIRECTORY_READER_TEST): $(DIRECTORY_READER_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) $(DIRECTORY_READER_FLAGS) -O2 tests/directory_reader_test.c src/utils/directory_reader.c $(LDFLAGS) -o $@

$(DIRECTORY_READER_SANITIZE): $(DIRECTORY_READER_DEPS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HOST_FLAGS) $(DIRECTORY_READER_FLAGS) -O1 $(SANITIZE_FLAGS) tests/directory_reader_test.c src/utils/directory_reader.c $(LDFLAGS) -o $@
