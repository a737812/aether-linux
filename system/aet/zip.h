/* Minimal ZIP reader/writer built on zlib (deflate raw) for Aether packages */
#ifndef AETHER_ZIP_H
#define AETHER_ZIP_H

#include <stddef.h>

/* Iterate over entries of a zip file. Callback returns 0 to continue, non-zero to abort. */
typedef int (*zip_iter_fn)(const char *name, const unsigned char *data, size_t size, void *user);
int zip_read_file(const char *path, zip_iter_fn fn, void *user);

/* Write a zip file from an array of entries (order preserved). Returns 0 on success. */
int zip_write_file(const char *path, const char **names, const unsigned char *const *datas,
                   const size_t *sizes, int count);

#endif
