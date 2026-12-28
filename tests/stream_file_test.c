#include <stdlib.h>
#include <unistd.h>
#include <acutest.h>

#include "utils/stream_file.h"

static void test_stream_lifetime(void) {
    char path[] = "/tmp/n64-stream-test-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT(fd >= 0);
    TEST_ASSERT(write(fd, "abc", 3) == 3);
    TEST_ASSERT(close(fd) == 0);

    TEST_CHECK(!stream_file_mutation_blocked(false));
    FILE *file = stream_file_open(path);
    TEST_ASSERT(file != NULL);
    TEST_CHECK(stream_file_mutation_blocked(false));
    TEST_CHECK(fgetc(file) == 'a');
    TEST_CHECK(fseek(file, 0, SEEK_END) == 0);
    TEST_CHECK(fgetc(file) == EOF);
    /* At EOF (or paused) the stream still owns its file. */
    TEST_CHECK(stream_file_mutation_blocked(false));
    stream_file_close(&file);
    TEST_CHECK(file == NULL);
    TEST_CHECK(!stream_file_mutation_blocked(false));
    stream_file_close(&file);
    stream_file_close(NULL);
    TEST_CHECK(!stream_file_mutation_blocked(false));
    TEST_CHECK(unlink(path) == 0);
}

static void test_multiple_streams(void) {
    char path[] = "/tmp/n64-stream-test-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT(fd >= 0);
    TEST_ASSERT(close(fd) == 0);

    FILE *first = stream_file_open(path);
    FILE *second = stream_file_open(path);
    TEST_ASSERT(first != NULL && second != NULL);
    TEST_CHECK(stream_file_mutation_blocked(false));
    stream_file_close(&first);
    TEST_CHECK(stream_file_mutation_blocked(false));
    stream_file_close(&second);
    TEST_CHECK(!stream_file_mutation_blocked(false));
    TEST_CHECK(unlink(path) == 0);
}

static void test_failed_open(void) {
    char path[] = "/tmp/n64-stream-test-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT(fd >= 0);
    TEST_ASSERT(close(fd) == 0);
    TEST_ASSERT(unlink(path) == 0);
    FILE *file = stream_file_open(path);
    TEST_CHECK(file == NULL);
    TEST_CHECK(!stream_file_mutation_blocked(false));
    stream_file_close(&file);
    TEST_CHECK(!stream_file_mutation_blocked(false));
}

static void test_archive_policy(void) {
    TEST_CHECK(stream_file_mutation_blocked(true));
    TEST_CHECK(!stream_file_mutation_blocked(false));

    char path[] = "/tmp/n64-stream-test-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT(fd >= 0);
    TEST_ASSERT(close(fd) == 0);
    FILE *file = stream_file_open(path);
    TEST_ASSERT(file != NULL);
    TEST_CHECK(stream_file_mutation_blocked(true));
    stream_file_close(&file);
    TEST_CHECK(stream_file_mutation_blocked(true));
    TEST_CHECK(!stream_file_mutation_blocked(false));
    TEST_CHECK(unlink(path) == 0);
}

TEST_LIST = {
    {"stream_lifetime", test_stream_lifetime},
    {"multiple_streams", test_multiple_streams},
    {"failed_open", test_failed_open},
    {"archive_policy", test_archive_policy},
    {NULL, NULL}
};
