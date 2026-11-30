#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "lib/sha256.h"

typedef struct __attribute((packed)) {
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

// Build Merkle 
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


int main(int argc, char *argv[]) {
    
    //parser state variables: gotta be everywhere(global)
    int prev_was_ff = 0;
    int in_frame = 0;
    unsigned long frame_count = 0;

    //we writin the cmd 
    char cmd[512];
    //here we pipe our genuine webcame of mac to be the one providing frames!!!!
    snprintf(cmd, sizeof(cmd), "ffmpeg -f avfoundation -framerate 30 -video_size 1280x720 -i \"default\" -c:v mjpeg -pix_fmt yuv420p -q:v 5 -f mjpeg -");
    FILE *pipe = popen(cmd, "r");
    FILE *footage = fopen("footage.mjpeg", "wb");
    FILE *records = fopen("records.bin", "wb");
    
    //genesis hash -> origin -> first hash
    uint8_t prev_hash[32];
    memset(prev_hash, 0, 32);

    //frame accumulation thingy
    size_t max_frame_size = 2 * 1024 * 1024;
    uint8_t *frame_buffer = malloc(max_frame_size);
    size_t frame_len = 0;

    uint8_t buffer[4096];
    size_t byte_read;
    while((byte_read = fread(buffer, 1, sizeof(buffer), pipe)) > 0){
        for (size_t i = 0; i < byte_read; i++) {
            uint8_t current_byte = buffer[i];

            //start of img
            if(prev_was_ff && current_byte == 0xD8){
                in_frame = 1;
                frame_len = 0;
                frame_buffer[frame_len++] = 0xFF;
                frame_buffer[frame_len++] = 0xD8;
                // printf("Frame %lu started\n", frame_count);
            }
            //accumulate frame
            else if (in_frame){
                if (frame_len < max_frame_size){
                    frame_buffer[frame_len++] = current_byte;
                }
            }

            if(prev_was_ff && current_byte == 0xD9){
                in_frame = 0;
                //read hashing pls i copied ts
                // --- HASH CHAINING ---
                SHA256_CTX ctx;
                sha256_init(&ctx);
                    // Feed previous hash
                sha256_update(&ctx, prev_hash, 32);
                    // Feed frame ID
                sha256_update(&ctx, (uint8_t *)&frame_count, sizeof(frame_count));
                    // Feed raw frame bytes from our bucket
                sha256_update(&ctx, frame_buffer, frame_len);
                uint8_t current_hash[32];
                sha256_final(&ctx, current_hash);
                    // Write raw frame to footage.mjpeg
                fwrite(frame_buffer, 1, frame_len, footage);
                    // Write record to records.bin using standard fwrite
                Framerecord rec;
                rec.frame_id = frame_count;
                rec.length = (uint32_t)frame_len;
                memcpy(rec.hash, current_hash, 32);
                fwrite(&rec, sizeof(Framerecord), 1, records);
                    // Update prev_hash for the next frame's chain
                memcpy(prev_hash, current_hash, 32);
                frame_count++;
                //printf("frame %lu ended\n", frame_count);
            }
            prev_was_ff = (current_byte == 0xFF); 
            //this is a single line if-else statement. if true prev_was_ff = 1 else 0
        }
    }
    free(frame_buffer); //hmm i wonder how much time i spent here
    fclose(footage);
    fclose(records);
    pclose(pipe);
    printf("Total frames detected: %lu\n", frame_count);
    return 0;
}




// #include <time.h>

// char footage_filename[256];
// char records_filename[256];

// time_t now = time(NULL);
// snprintf(footage_filename, sizeof(footage_filename), "footage_%ld.mjpeg", now);
// snprintf(records_filename, sizeof(records_filename), "records_%ld.bin", now);

// FILE *footage = fopen(footage_filename, "wb");
// FILE *records = fopen(records_filename, "wb");

