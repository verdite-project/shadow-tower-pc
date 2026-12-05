/* The save state file (port/platform/state_file.h). Host code. */
#include "state_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include <port/lz4_block.h>

#define BLOCK_SIZE 0x400000u

uint64_t state_hash(uint64_t hash, const void *data, size_t size) {
    const uint8_t *p = data;
    size_t i = 0;

    for (; i + 8 <= size; i += 8) {
        uint64_t word;

        memcpy(&word, p + i, 8);
        hash = (hash ^ word) * 0x100000001B3ull;
        hash ^= hash >> 29;
    }
    for (; i < size; i++) {
        hash = (hash ^ p[i]) * 0x100000001B3ull;
    }
    return hash;
}

int state_read_header(const char *path, StateHeader *header) {
    FILE *file = fopen(path, "rb");
    int ok;

    if (file == NULL) {
        return 0;
    }
    memset(header, 0, sizeof(*header));
    ok = fread(header, 1, sizeof(*header), file) >= 16 && memcmp(header->magic, STATE_MAGIC, 8) == 0;
    fclose(file);
    return ok;
}

static int replace_file(const char *from, const char *to) {
#ifdef _WIN32
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return rename(from, to) == 0;
#endif
}

int state_write_file(const char *path, StateHeader *header, const uint8_t *body, size_t size) {
    char temp[1100];
    FILE *file;
    uint8_t *packed = malloc(BLOCK_SIZE + BLOCK_SIZE / 255 + 16);
    uint32_t *table = malloc(sizeof(uint32_t) << LZ_HASH_BITS);
    size_t at;
    int ok;

    header->body_size = size;
    header->body_hash = state_hash(STATE_HASH_SEED, body, size);
    snprintf(temp, sizeof(temp), "%s.part", path);
    file = packed != NULL && table != NULL ? fopen(temp, "wb") : NULL;
    if (file == NULL) {
        free(packed);
        free(table);
        return 0;
    }
    ok = fwrite(header, sizeof(*header), 1, file) == 1;
    for (at = 0; ok && at < size; at += BLOCK_SIZE) {
        uint32_t sizes[2];
        size_t n = size - at < BLOCK_SIZE ? size - at : BLOCK_SIZE;
        size_t packed_size = lz_compress(body + at, n, packed, table);
        const uint8_t *data = packed;

        if (packed_size >= n) {
            packed_size = n;
            data = body + at;
        }
        sizes[0] = (uint32_t)n;
        sizes[1] = (uint32_t)packed_size;
        ok = fwrite(sizes, sizeof(sizes), 1, file) == 1 && fwrite(data, 1, packed_size, file) == packed_size;
    }
    free(packed);
    free(table);
    if (fclose(file) != 0) {
        ok = 0;
    }
    if (ok) {
        ok = replace_file(temp, path);
    }
    if (!ok) {
        remove(temp);
    }
    return ok;
}

const char *state_read_file(const char *path, StateHeader *header, uint8_t **body) {
    FILE *file = fopen(path, "rb");
    uint8_t *packed = NULL;
    uint8_t *data = NULL;
    const char *error = NULL;
    size_t at;

    *body = NULL;
    if (file == NULL) {
        return "there is no such file";
    }
    if (fread(header, sizeof(*header), 1, file) != 1 || memcmp(header->magic, STATE_MAGIC, 8) != 0) {
        error = "it is not a save state";
    } else if (header->version != STATE_VERSION || header->header_size != sizeof(*header)) {
        error = "it is a save state of another version of the format";
    } else if (header->body_size > ((uint64_t)1 << 32) || (data = malloc(header->body_size ? header->body_size : 1)) == NULL ||
               (packed = malloc(BLOCK_SIZE)) == NULL) {
        error = "out of memory";
    }
    for (at = 0; error == NULL && at < header->body_size; at += BLOCK_SIZE) {
        uint32_t sizes[2];
        size_t n = header->body_size - at < BLOCK_SIZE ? (size_t)(header->body_size - at) : BLOCK_SIZE;

        if (fread(sizes, sizeof(sizes), 1, file) != 1 || sizes[0] != n || sizes[1] > n ||
            fread(packed, 1, sizes[1], file) != sizes[1]) {
            error = "the file is cut short or damaged";
        } else if (sizes[1] == n) {
            memcpy(data + at, packed, n);
        } else if (!lz_decompress(packed, sizes[1], data + at, n)) {
            error = "the file is damaged";
        }
    }
    if (error == NULL && state_hash(STATE_HASH_SEED, data, header->body_size) != header->body_hash) {
        error = "the file is damaged (its hash does not match)";
    }
    free(packed);
    fclose(file);
    if (error != NULL) {
        free(data);
        return error;
    }
    *body = data;
    return NULL;
}
