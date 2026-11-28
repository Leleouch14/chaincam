# Cryptographic Blackbox: Master Project Checklist (Local Provenance Focus)

- [x] **Phase 1: MJPEG Stream Ingestion Parser**
  - Buffer-safe SOI (`0xFF 0xD8`) and EOI (`0xFF 0xD9`) marker scanner.
  - POSIX `popen()` integration with `ffmpeg` inside C.
  - Split-marker boundary handling across rolling 4 KB `fread()` chunks.

- [x] **Phase 2: Hash Chaining & Append-Only Storage (`records.bin`)**
  - Define packed `FrameRecord` struct (`__attribute__((packed))`).
  - Vendor `sha256.c`/`.h`.
  - Hash chaining implementation ($\text{hash}_i = \text{SHA256}(\text{hash}_{i-1} \parallel \text{frame\_id} \parallel \text{bytes})$).
  - Append-only logging to `records.bin` and raw stream dump to `footage.mjpeg`.

- [ ] **Phase 3: Binary Merkle Tree & Offline Tamper Verifier (`--verify`)**
  - RFC 6962 domain-separated binary Merkle tree builder (`0x00` leaf, `0x01` internal node).
  - Offline tamper verifier CLI reading `records.bin` and `footage.mjpeg`.
  - Detecting byte-level corruption, frame insertion/deletion, or hash chain breakage.

---

## Future Prospects & Post-Submission Bonus (Ethereum / Testnet)

- [ ] **Phase 4: Raw Ethereum Tx in Pure C (Base Sepolia)**
  - Custom RLP encoder + EIP-155 transaction signing using `micro-ecc` (`secp256k1`).
  - libcurl JSON-RPC client (`eth_sendRawTransaction`).
- [ ] **Phase 5: On-Chain Anchoring & Cron Automation**
  - Periodic cron job anchoring the Merkle root to a Solidity smart contract (`Registry.sol`).




--- 
old file 
Phase 2: Hash Chaining, Signing & Append-Only Storage**
  - Define packed 124-byte `FrameRecord` struct.
  - Vendor `sha256.c`/`.h` and `micro-ecc` (`secp256k1`).
  - Implement key generation (`--keygen`) and append-only logging (`records.bin` + `flock`).
  - Hash chaining ($\text{hash}_i = \text{SHA256}(\text{hash}_{i-1} \parallel \text{frame\_id} \parallel \text{timestamp} \parallel \text{bytes})$).
  - *Pitfalls & Fixes Encountered:*
    - **Linker Error (`Undefined symbols for architecture arm64: _sha256_*`):** Forgetting to pass `lib/sha256.c` to `gcc` when compiling. Fix: compile with `gcc -O2 cam.c lib/sha256.c -o cam`.
    - **Struct Attribute Typo:** Using `attribute((packed))` instead of `__attribute__((packed))`.
    - **Struct Casing Mismatch:** Defining `Framerecord` (lowercase `r`) but referencing `FrameRecord` (capital `R`). C is strictly case-sensitive.
    - **Undeclared Variables:** Using `frame_id` without declaring or initializing it in `main()`.
  - *TODO / Refactoring (Saved for later):*
    - **Frame Logic Flow Cleanup:** Refactor the frame accumulation and end-marker (`0xFF 0xD9`) check into a clean nested state structure (`if (!in_frame)` vs `else if (in_frame)`) to avoid loose, independent `if` statements.

