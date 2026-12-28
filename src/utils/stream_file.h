#ifndef STREAM_FILE_H
#define STREAM_FILE_H

#include <stdbool.h>
#include <stdio.h>

/**
 * Open a read-only file that may stay open across menu iterations.
 * Every successful open must be paired with stream_file_close().
 */
FILE *stream_file_open(const char *path);

/** Close a tracked stream and clear its owning pointer; NULL is harmless. */
void stream_file_close(FILE **file);

/**
 * FatFs does not reliably protect open files. Conservatively reject external
 * destructive operations anywhere on storage while a stream or archive exists.
 * Called on the menu thread, like the stream open/close functions.
 */
bool stream_file_mutation_blocked(bool archive_open);

#endif
