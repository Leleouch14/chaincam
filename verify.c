#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lib/sha256.h"

enum {
    FRAME_ID_SIZE = 8,
    FRAME_LENGTH_SIZE = 4,
    RECORD_HASH_OFFSET = FRAME_ID_SIZE + FRAME_LENGTH_SIZE,
    RECORD_SIZE = RECORD_HASH_OFFSET + SHA256_BLOCK_SIZE
};

enum {
    VERIFY_OK = 0,
    VERIFY_MISMATCH = 1,
    VERIFY_ERROR = 2
};

/* Decode a frame ID or length from the record, starting with the least significant byte. */
static uint64_t read_little_endian(const uint8_t *bytes, size_t length)
{
    uint64_t value = 0;
    for (size_t i = 0; i < length; i++) {
        value |= (uint64_t)bytes[i] << (8 * i);
    }
    return value;
}

/*
 * Read the two files together. Each record gives the length of the next frame.
 * Recompute its hash using the previous hash, frame ID, and frame bytes.
 * Report the first mismatch or read error, or print how many frames passed.
 */
static int verify(FILE *records, FILE *footage, size_t frame_id_bytes)
{
    uint8_t record[RECORD_SIZE];
    uint8_t previous_hash[SHA256_BLOCK_SIZE] = {0};
    uint8_t buffer[4096];
    uint64_t frame_index = 0;

    for (;;) {
        size_t count = fread(record, 1, sizeof record, records);
        if (ferror(records)) {
            fprintf(stderr, "Error reading record %" PRIu64 ".\n", frame_index);
            return VERIFY_ERROR;
        }
        if (count == 0) {
            break;
        }
        if (count != sizeof record) {
            fprintf(stderr, "Incomplete record at frame %" PRIu64 ".\n", frame_index);
            return VERIFY_MISMATCH;
        }

        uint64_t frame_id = read_little_endian(record, FRAME_ID_SIZE);
        if (frame_id != frame_index || (frame_id_bytes == 4 && frame_id > UINT32_MAX)) {
            fprintf(stderr, "Unexpected frame ID %" PRIu64 " at record %" PRIu64 ".\n",
                    frame_id, frame_index);
            return VERIFY_MISMATCH;
        }

        uint64_t remaining = read_little_endian(record + FRAME_ID_SIZE, FRAME_LENGTH_SIZE);
        SHA256_CTX ctx;
        sha256_init(&ctx);
        sha256_update(&ctx, previous_hash, sizeof previous_hash);
        /* The writer hashes unsigned long but stores a uint64_t in each record. */
        sha256_update(&ctx, record, frame_id_bytes);

        while (remaining > 0) {
            size_t chunk = remaining < sizeof buffer ? (size_t)remaining : sizeof buffer;
            if (fread(buffer, 1, chunk, footage) != chunk) {
                if (ferror(footage)) {
                    fprintf(stderr, "Error reading footage at frame %" PRIu64 ".\n", frame_index);
                    return VERIFY_ERROR;
                }
                fprintf(stderr, "Missing footage bytes at frame %" PRIu64 ".\n", frame_index);
                return VERIFY_MISMATCH;
            }
            sha256_update(&ctx, buffer, chunk);
            remaining -= chunk;
        }

        uint8_t current_hash[SHA256_BLOCK_SIZE];
        sha256_final(&ctx, current_hash);
        if (memcmp(current_hash, record + RECORD_HASH_OFFSET, sizeof current_hash) != 0) {
            fprintf(stderr, "Hash chain mismatch at frame %" PRIu64 ".\n", frame_index);
            return VERIFY_MISMATCH;
        }

        memcpy(previous_hash, current_hash, sizeof previous_hash);
        frame_index++;
    }

    if (fgetc(footage) != EOF) {
        fprintf(stderr, "Extra footage bytes after %" PRIu64 " recorded frames.\n", frame_index);
        return VERIFY_MISMATCH;
    }
    if (ferror(footage)) {
        fprintf(stderr, "Error checking the end of the footage.\n");
        return VERIFY_ERROR;
    }
    if (frame_index == 0) {
        fprintf(stderr, "No recorded frames to verify.\n");
        return VERIFY_ERROR;
    }

    printf("Hash chain consistent across %" PRIu64 " frames.\n", frame_index);
    return VERIFY_OK;
}

/* Read CLI options, open both files in binary mode, and return the verifier's exit code. */
int main(int argc, char *argv[])
{
    size_t frame_id_bytes = sizeof(unsigned long);
    int first_path = 1;
    if (argc >= 3 && strcmp(argv[1], "--frame-id-bytes") == 0) {
        if (strcmp(argv[2], "4") == 0) {
            frame_id_bytes = 4;
        } else if (strcmp(argv[2], "8") == 0) {
            frame_id_bytes = 8;
        } else {
            fprintf(stderr, "--frame-id-bytes must be 4 or 8.\n");
            return VERIFY_ERROR;
        }
        first_path = 3;
    }

    int path_count = argc - first_path;
    if (path_count != 0 && path_count != 2) {
        fprintf(stderr, "Usage: %s [--frame-id-bytes 4|8] [records.bin footage.mjpeg]\n", argv[0]);
        return VERIFY_ERROR;
    }

    const char *records_path = path_count == 2 ? argv[first_path] : "records.bin";
    const char *footage_path = path_count == 2 ? argv[first_path + 1] : "footage.mjpeg";
    FILE *records = fopen(records_path, "rb");
    if (records == NULL) {
        perror(records_path);
        return VERIFY_ERROR;
    }
    FILE *footage = fopen(footage_path, "rb");
    if (footage == NULL) {
        perror(footage_path);
        fclose(records);
        return VERIFY_ERROR;
    }

    int result = verify(records, footage, frame_id_bytes);
    fclose(footage);
    fclose(records);
    return result;
}
