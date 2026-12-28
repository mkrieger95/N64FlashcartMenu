#include <assert.h>

#include "stream_file.h"

static unsigned active_streams;

FILE *stream_file_open(const char *path) {
    FILE *file = fopen(path, "rb");
    if (file) {
        ++active_streams;
    }
    return file;
}

void stream_file_close(FILE **file) {
    if (!file || !*file) {
        return;
    }
    assert(active_streams > 0);
    fclose(*file);
    *file = NULL;
    --active_streams;
}

bool stream_file_mutation_blocked(bool archive_open) {
    return archive_open || active_streams != 0;
}
