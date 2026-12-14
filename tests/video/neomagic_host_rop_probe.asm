; Real-DOS NM2093 host-transfer raster operation and clipping batch.
; nasm -f bin tests/video/neomagic_host_rop_probe.asm -o NMHROP.COM
%define NM_HOSTROP_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
