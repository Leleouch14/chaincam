#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "lib/sha256.h"

typedef struct __attribute__((packed)) {
    uint64_t frame_id;
    uint32_t length;
    uint8_t hash[32];
} Framerecord;

// Helper to compute RFC 6962 leaf hash: SHA256(0x00 || hash)
void compute_leaf_hash(const uint8_t *input_hash, uint8_t *out_leaf_hash) {
    SHA256_CTX ctx;
    sha256_init(&ctx);
    uint8_t prefix = 0x00; //this tells ki ye ek leaf hai
    sha256_update(&ctx, &prefix, 1);
    sha256_update(&ctx, (uint8_t *)input_hash, 32);
    sha256_final(&ctx, out_leaf_hash);
}

// Helper to compute RFC 6962 internal node hash: SHA256(0x01 || left || right)
void compute_internal_hash(const uint8_t *left, const uint8_t *right, uint8_t *out_parent) {
    SHA256_CTX ctx;
    sha256_init(&ctx);
    uint8_t prefix = 0x01;
    sha256_update(&ctx, &prefix, 1);
    sha256_update(&ctx, (uint8_t *)left, 32);
    sha256_update(&ctx, (uint8_t *)right, 32);
    sha256_final(&ctx, out_parent);
}

// Build Merkle root from an array of 32-byte hashes
void build_merkle_root(uint8_t *hashes[], size_t count, uint8_t *out_root) {
    if (count == 0) {
        memset(out_root, 0, 32);
        return;
    }
    if (count == 1) {
        compute_leaf_hash(hashes[0], out_root);
        return;
    }

    // Allocate current level leaves
    size_t current_count = count;
    uint8_t **current_level = malloc(current_count * sizeof(uint8_t *));
    for (size_t i = 0; i < count; i++) {
        current_level[i] = malloc(32);
        compute_leaf_hash(hashes[i], current_level[i]);
    }

    while (current_count > 1) {
        size_t next_count = (current_count + 1) / 2;
        uint8_t **next_level = malloc(next_count * sizeof(uint8_t *));

        for (size_t i = 0; i < current_count; i += 2) {
            next_level[i / 2] = malloc(32);
            if (i + 1 < current_count) {
                compute_internal_hash(current_level[i], current_level[i + 1], next_level[i / 2]);
            } else {
                // Odd node out: duplicate the last node
                compute_internal_hash(current_level[i], current_level[i], next_level[i / 2]);
            }
        }

        // Free current level
        for (size_t i = 0; i < current_count; i++) {
            free(current_level[i]);
        }
        free(current_level);

        current_level = next_level;
        current_count = next_count;
    }

    memcpy(out_root, current_level[0], 32);
    free(current_level[0]);
    free(current_level);
}

void print_hex(const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        printf("%02x", buf[i]);
    }
    printf("\n");
}

int do_ingest(const char *video_path) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "ffmpeg -i \"%s\" -f mjpeg -", video_path);
    FILE *pipe = popen(cmd, "r");
    if (!pipe) {
        fprintf(stderr, "Failed to run ffmpeg pipe\n");
        return 1;
    }

    FILE *footage = fopen("footage.mjpeg", "wb");
    FILE *records = fopen("records.bin", "wb");
    if (!footage || !records) {
        fprintf(stderr, "Failed to open output files\n");
        pclose(pipe);
        return 1;
    }

    uint8_t prev_hash[32];
    memset(prev_hash, 0, 32);

    size_t max_frame_size = 2 * 1024 * 1024;
    uint8_t *frame_buffer = malloc(max_frame_size);
    size_t frame_len = 0;

    int prev_was_ff = 0;
    int in_frame = 0;
    unsigned long frame_count = 0;

    uint8_t buffer[4096];
    size_t byte_read;

    while ((byte_read = fread(buffer, 1, sizeof(buffer), pipe)) > 0) {
        for (size_t i = 0; i < byte_read; i++) {
            uint8_t current_byte = buffer[i];

            if (prev_was_ff && current_byte == 0xD8) {
                in_frame = 1;
                frame_len = 0;
                frame_buffer[frame_len++] = 0xFF;
                frame_buffer[frame_len++] = 0xD8;
            } else if (in_frame) {
                if (frame_len < max_frame_size) {
                    frame_buffer[frame_len++] = current_byte;
                }
                if (prev_was_ff && current_byte == 0xD9) {
                    in_frame = 0;

                    // Hash chaining
                    SHA256_CTX ctx;
                    sha256_init(&ctx);
                    sha256_update(&ctx, prev_hash, 32);
                    sha256_update(&ctx, (uint8_t *)&frame_count, sizeof(frame_count));
                    sha256_update(&ctx, frame_buffer, frame_len);
                    
                    uint8_t current_hash[32];
                    sha256_final(&ctx, current_hash);

                    fwrite(frame_buffer, 1, frame_len, footage);

                    Framerecord rec;
                    rec.frame_id = frame_count;
                    rec.length = (uint32_t)frame_len;
                    memcpy(rec.hash, current_hash, 32);
                    fwrite(&rec, sizeof(Framerecord), 1, records);

                    memcpy(prev_hash, current_hash, 32);
                    frame_count++;
                }
            }
            prev_was_ff = (current_byte == 0xFF);
        }
    }

    free(frame_buffer);
    fclose(footage);
    fclose(records);
    pclose(pipe);

    printf("Ingestion complete. Total frames processed: %lu\n", frame_count);
    return 0;
}

int do_verify() {
    FILE *records = fopen("records.bin", "rb");
    FILE *footage = fopen("footage.mjpeg", "rb");
    if (!records || !footage) {
        fprintf(stderr, "Error: records.bin or footage.mjpeg not found. Run ingestion first.\n");
        if (records) fclose(records);
        if (footage) fclose(footage);
        return 1;
    }

    // Get record count
    fseek(records, 0, SEEK_END);
    long rec_file_size = ftell(records);
    rewind(records);
    size_t total_records = rec_file_size / sizeof(Framerecord);

    if (total_records == 0) {
        printf("No records found in records.bin\n");
        fclose(records);
        fclose(footage);
        return 0;
    }

    Framerecord *recs = malloc(total_records * sizeof(Framerecord));
    fread(recs, sizeof(Framerecord), total_records, records);
    fclose(records);

    // Re-scan footage.mjpeg and verify hash chain
    uint8_t prev_hash[32];
    memset(prev_hash, 0, 32);

    size_t max_frame_size = 2 * 1024 * 1024;
    uint8_t *frame_buffer = malloc(max_frame_size);
    size_t frame_len = 0;
    int prev_was_ff = 0;
    unsigned long current_rec_idx = 0;

    // Read all footage bytes
    fseek(footage, 0, SEEK_END);
    long footage_size = ftell(footage);
    rewind(footage);
    uint8_t *footage_bytes = malloc(footage_size);
    fread(footage_bytes, 1, footage_size, footage);
    fclose(footage);

    // Parse frames from footage_bytes
    uint8_t **leaf_hashes = malloc(total_records * sizeof(uint8_t *));
    for (size_t i = 0; i < total_records; i++) {
        leaf_hashes[i] = malloc(32);
    }

    int in_frame = 0;

    for (long i = 0; i < footage_size; i++) {
        uint8_t current_byte = footage_bytes[i];

        if (prev_was_ff && current_byte == 0xD8) {
            in_frame = 1;
            frame_len = 0;
            frame_buffer[frame_len++] = 0xFF;
            frame_buffer[frame_len++] = 0xD8;
        } else if (in_frame) {
            if (frame_len < max_frame_size) {
                frame_buffer[frame_len++] = current_byte;
            }
            if (prev_was_ff && current_byte == 0xD9) {
                in_frame = 0;

                if (current_rec_idx >= total_records) {
                    fprintf(stderr, "TAMPER DETECTED: More frames in footage than in records.bin!\n");
                    return 1;
                }

                // Verify hash chain
                SHA256_CTX ctx;
                sha256_init(&ctx);
                sha256_update(&ctx, prev_hash, 32);
                sha256_update(&ctx, (uint8_t *)&current_rec_idx, sizeof(current_rec_idx));
                sha256_update(&ctx, frame_buffer, frame_len);

                uint8_t computed_hash[32];
                sha256_final(&ctx, computed_hash);

                if (memcmp(computed_hash, recs[current_rec_idx].hash, 32) != 0) {
                    fprintf(stderr, "TAMPER DETECTED at frame %lu: Hash mismatch!\n", current_rec_idx);
                    return 1;
                }

                memcpy(leaf_hashes[current_rec_idx], computed_hash, 32);
                memcpy(prev_hash, computed_hash, 32);
                current_rec_idx++;
            }
        }
        prev_was_ff = (current_byte == 0xFF);
    }

    if (current_rec_idx != total_records) {
        fprintf(stderr, "TAMPER DETECTED: Frame count mismatch between records (%lu) and parsed footage (%lu)!\n", total_records, current_rec_idx);
        return 1;
    }

    // Build Merkle Root
    uint8_t merkle_root[32];
    build_merkle_root(leaf_hashes, total_records, merkle_root);

    printf("SUCCESS: Footage and records.bin are VALID!\n");
    printf("Total Verified Frames: %lu\n", total_records);
    printf("Computed Merkle Root: ");
    print_hex(merkle_root, 32);

    // Clean up
    for (size_t i = 0; i < total_records; i++) {
        free(leaf_hashes[i]);
    }
    free(leaf_hashes);
    free(recs);
    free(frame_buffer);
    free(footage_bytes);

    return 0;
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printf("Usage:\n");
        printf("  %s --ingest <video_file>\n", argv[0]);
        printf("  %s --verify\n", argv[0]);
        return 1;
    }

    if (strcmp(argv[1], "--ingest") == 0) {
        if (argc < 3) {
            printf("Usage: %s --ingest <video_file>\n", argv[0]);
            return 1;
        }
        return do_ingest(argv[2]);
    } else if (strcmp(argv[1], "--verify") == 0) {
        return do_verify();
    } else {
        printf("Unknown option: %s\n", argv[1]);
        return 1;
    }
}
