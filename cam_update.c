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


// 16 colours, one per hex digit. viewer.html uses the exact same list,
// so a checkpoint looks identical in the terminal and in the browser.
static const int FP_RGB[16][3] = {
    {230,25,75},{60,180,75},{255,225,25},{0,130,200},{245,130,48},{145,30,180},{70,240,240},{240,50,230},
    {210,245,60},{250,190,212},{0,128,128},{220,190,255},{170,110,40},{255,250,200},{128,0,0},{255,255,255}
};

// one line per frame: id, size, hash with each hex digit in its own colour
static void print_ticker(unsigned long id, size_t len, const uint8_t *h) {
    printf("\033[90m#%07lu\033[0m %6.1f KB  ", id, len / 1024.0);
    for (int i = 0; i < 16; i++) {
        int n[2] = { h[i] >> 4, h[i] & 15 };
        for (int k = 0; k < 2; k++)
            printf("\033[38;2;%d;%d;%dm%x", FP_RGB[n[k]][0], FP_RGB[n[k]][1], FP_RGB[n[k]][2], n[k]);
    }
    printf("\033[0m\n");
}

// big 8x8 colour grid of the chain head (64 hex digits) for a witness to photograph.
// also appended to checkpoints.log
static void print_checkpoint(unsigned long id, const uint8_t *h) {
    printf("\n\033[1;97m  ==== CHECKPOINT  frame #%lu ====\033[0m\n", id);
    for (int row = 0; row < 8; row++) {
        for (int rep = 0; rep < 2; rep++) {
            printf("  ");
            for (int col = 0; col < 8; col++) {
                int d = row * 8 + col;
                int n = d % 2 == 0 ? h[d / 2] >> 4 : h[d / 2] & 15;
                printf("\033[48;2;%d;%d;%dm      ", FP_RGB[n][0], FP_RGB[n][1], FP_RGB[n][2]);
            }
            printf("\033[0m\n");
        }
    }
    printf("  ");
    print_hex(h, 32);
    printf("\n");
    FILE *log = fopen("checkpoints.log", "a");
    if (log) {
        fprintf(log, "%lu ", id);
        for (int i = 0; i < 32; i++) fprintf(log, "%02x", h[i]);
        fprintf(log, "\n");
        fclose(log);
    }
    fflush(stdout);
}

int main(int argc, char *argv[]) {
    
    //parser state variables: gotta be everywhere(global)
    int prev_was_ff = 0;
    int in_frame = 0;
    unsigned long frame_count = 0;

    // demo options:
    //   ./cam                      webcam (default)
    //   ./cam -c 150               checkpoint every 150 frames (default 300 = ~10 s)
    //   ./cam -i backup.mp4        play a file in real time instead of the webcam (fallback)
    //   ./cam -q                   no per-frame ticker, checkpoints only
    unsigned long checkpoint_every = 300;
    const char *input_file = NULL;
    int quiet = 0;
    for (int a = 1; a < argc; a++) {
        if (strcmp(argv[a], "-c") == 0 && a + 1 < argc) checkpoint_every = strtoul(argv[++a], NULL, 10);
        else if (strcmp(argv[a], "-i") == 0 && a + 1 < argc) input_file = argv[++a];
        else if (strcmp(argv[a], "-q") == 0) quiet = 1;
    }
    if (checkpoint_every == 0) checkpoint_every = 300;

    //we writin the cmd
    char cmd[1024];
    if (input_file) {
        // -re = read at native speed so a file behaves like a live camera
        snprintf(cmd, sizeof(cmd), "ffmpeg -nostdin -loglevel error -re -i \"%s\" -c:v mjpeg -pix_fmt yuvj420p -q:v 5 -f mjpeg -", input_file);
    } else {
        //here we pipe our genuine webcame of mac to be the one providing frames!!!!
        // -nostdin: ffmpeg won't eat keystrokes, -loglevel error: keeps the ticker clean
        snprintf(cmd, sizeof(cmd), "ffmpeg -nostdin -loglevel error -f avfoundation -framerate 30 -video_size 1280x720 -i \"default\" -c:v mjpeg -pix_fmt yuv420p -q:v 5 -f mjpeg -");
    }
    FILE *pipe = popen(cmd, "r");
    printf("\033[1mchaincam\033[0m  recording -> footage.mjpeg + records.bin   checkpoint every %lu frames\n\n", checkpoint_every);
    FILE *footage = fopen("footage.mjpeg", "wb");
    FILE *records = fopen("records.bin", "wb");
    FILE *cplog = fopen("checkpoints.log", "w"); // fresh log per recording
    if (cplog) fclose(cplog);
    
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
                    // flush every frame: if the camera is killed (Ctrl+C / power cut),
                    // everything up to the last finished frame is already on disk
                fflush(footage);
                fflush(records);
                    // Update prev_hash for the next frame's chain
                memcpy(prev_hash, current_hash, 32);
                if (!quiet) print_ticker(frame_count, frame_len, current_hash);
                if ((frame_count + 1) % checkpoint_every == 0) print_checkpoint(frame_count, current_hash);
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

