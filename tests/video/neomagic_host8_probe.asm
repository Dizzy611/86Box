; Real-DOS NM2093 aligned 8-bit host-transfer and XOR-fill batch.
; nasm -f bin tests/video/neomagic_host8_probe.asm -o NMH8A.COM
%define NM_HOST8_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
