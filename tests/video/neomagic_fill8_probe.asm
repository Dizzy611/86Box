; Real-DOS NM2093 8-bit coordinate fill foreground-lane comparison.
; nasm -f bin tests/video/neomagic_fill8_probe.asm -o NMF8.COM
%define NM_HOST8_CAPTURE 1
%define NM_HOST8_FILL_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
