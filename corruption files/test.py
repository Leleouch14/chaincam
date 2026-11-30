import os
import random

num_corruptions = 10

with open("footage.mjpeg", "r+b") as f:
    file_size = os.path.getsize("footage.mjpeg")
    offsets = random.sample(range(file_size), num_corruptions)

    for offset in offsets:
        f.seek(offset)
        b = f.read(1)
        f.seek(offset)
        f.write(bytes([b[0] ^ 0xFF]))

print(f"Corrupted {num_corruptions} random bytes at: {sorted(offsets)}")