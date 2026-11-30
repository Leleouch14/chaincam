with open("footage.mjpeg", "r+b") as f:
    f.seek(4000)
    b = f.read(1)
    f.seek(4000)
    f.write(bytes([b[0] ^ 0xFF]))
print("Corrupted byte at offset 4000")
