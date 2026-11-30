# ChainCam verifier

The offline demo helps someone check footage before they need to understand how the frame hashes work. The recording viewer uses a dark monitor frame, corner guides, and a timeline that reflects the verification result. A warm paper background and large, tightly spaced headline distinguish the page from the viewer.

The CSS variables in `demo.html` own the palette. Paper and ink define the page, dark defines the viewer, and muted colors carry supporting text. Red identifies the page accent and mismatch states. Green marks matching frames. Status text accompanies color. Use the system sans-serif for reading and a local monospace for timestamps, frame counts, and hashes.

The first visit gives the bundled sample the primary action. Once a recording opens, checking it becomes the primary action. File labels describe what to choose. The advanced controls and witness checkpoint are available on demand.

The page opens from disk. Keep assets inline, use local fonts, and keep the demo and its sample below 1,000,000 bytes.
