; Real-DOS NM2093 register and VGA monitor-sense probe.
; NASM: nasm -f bin neomagic_sense.asm -o NMSENSE.COM
bits 16
cpu 386
org 0x100

start:
    push cs
    pop ds
    push cs
    pop es
    mov dx, intro
    call print

    mov ax, 0xb101
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    cmp edx, 0x20494350
    jne no_device
    mov ax, 0xb102
    mov cx, 0x0003
    mov dx, 0x10c8
    xor si, si
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device

    xor cx, cx
    mov dx, filename
    mov ah, 0x5b
    int 0x21
    jc create_failed
    mov [file_handle], ax

    mov ah, 0x0f
    int 0x10
    mov [mode], al
    mov dx, 0x3cc
    in al, dx
    mov [misc], al
    xor ax, ax
    mov es, ax
    mov al, [es:0x489]
    mov [bda_489], al
    push cs
    pop es

    pushf
    cli
    mov dx, 0x3ce
    in al, dx
    mov [gr_index], al
    mov al, 9
    out dx, al
    inc dx
    in al, dx
    mov [gr09], al
    mov al, 0x26
    out dx, al
    mov si, gr_indices
    mov di, gr_values
    mov cx, gr_indices_end - gr_indices
.read_gr:
    dec dx
    lodsb
    out dx, al
    inc dx
    in al, dx
    stosb
    loop .read_gr
    dec dx
    mov al, 9
    out dx, al
    inc dx
    mov al, [gr09]
    out dx, al
    dec dx
    mov al, [gr_index]
    out dx, al

    mov dx, 0x3c6
    in al, dx
    mov [dac_mask], al
    mov dx, 0x3c7
    xor al, al
    out dx, al
    mov dx, 0x3c9
    in al, dx
    mov [dac0], al
    in al, dx
    mov [dac0 + 1], al
    in al, dx
    mov [dac0 + 2], al
    mov dx, 0x3c2
    in al, dx
    mov [sense_before], al

    mov dx, 0x3c6
    xor al, al
    out dx, al
    mov dx, 0x3c8
    xor al, al
    out dx, al
    inc dx
    mov al, 0x21
    out dx, al
    out dx, al
    out dx, al
    call read_sense
    mov [sense_gray], al

    mov dx, 0x3c8
    xor al, al
    out dx, al
    inc dx
    mov al, 0x10
    out dx, al
    mov al, 0x21
    out dx, al
    mov al, 0x10
    out dx, al
    call read_sense
    mov [sense_green], al

    mov dx, 0x3c6
    mov al, [dac_mask]
    out dx, al
    mov dx, 0x3c8
    xor al, al
    out dx, al
    inc dx
    mov al, [dac0]
    out dx, al
    mov al, [dac0 + 1]
    out dx, al
    mov al, [dac0 + 2]
    out dx, al
    call read_sense
    mov [sense_restored], al
    popf

    mov bx, [file_handle]
    mov dx, output
    mov cx, output_end - output
    mov ah, 0x40
    int 0x21
    jc write_failed
    cmp ax, output_end - output
    jne write_failed
    mov ah, 0x3e
    int 0x21
    jc close_failed
    mov dx, success
    call print
    mov ax, 0x4c00
    int 0x21

write_failed:
    mov bx, [file_handle]
    mov ah, 0x3e
    int 0x21
close_failed:
    mov dx, io_error
    jmp fail
create_failed:
    mov dx, create_error
    jmp fail
no_device:
    mov dx, device_error
fail:
    call print
    mov ax, 0x4c01
    int 0x21

read_sense:
    mov dx, 0x3c2
    mov cx, 1024
.settle:
    in al, dx
    loop .settle
    ret

print:
    mov ah, 9
    int 0x21
    ret

intro db 'NM2093 sense probe: use real DOS, not Windows.', 13, 10, '$'
success db 'Saved NMSENSE.BIN.', 13, 10, '$'
device_error db 'ERROR: PCI BIOS or NeoMagic 10C8:0003 not found.', 13, 10, '$'
create_error db 'ERROR: cannot create NMSENSE.BIN (already exists?).', 13, 10, '$'
io_error db 'ERROR: output write or close failed; discard NMSENSE.BIN.', 13, 10, '$'
filename db 'NMSENSE.BIN', 0
file_handle dw 0
gr_indices db 0x0e, 0x0f, 0x11, 0x15, 0x16, 0x20, 0x21, 0x25, 0x90, 0xa1, 0xaf
gr_indices_end:
output:
    db 'NMS1'
mode db 0
misc db 0
bda_489 db 0
gr_index db 0
gr09 db 0
gr_values times (gr_indices_end - gr_indices) db 0
dac_mask db 0
dac0 times 3 db 0
sense_before db 0
sense_gray db 0
sense_green db 0
sense_restored db 0
output_end:
