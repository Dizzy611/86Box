; Run in real DOS on a Pentium-class NeoMagic 128ZV system.
; NASM: nasm -f bin neomagic_grcap.asm -o NGRCAP2.COM
bits 16
cpu 586
org 0x100

%define SAMPLE_COUNT 6000
%define SAMPLE_BYTES 8
%define BUFFER_BYTES (SAMPLE_COUNT * SAMPLE_BYTES)

start:
    push cs
    pop ds
    push cs
    pop es
    cli
    mov ax, cs
    mov ss, ax
    mov sp, stack_top
    sti
    mov bx, (program_end - $$ + 0x100 + 15) / 16
    mov ah, 0x4a
    int 0x21
    jc no_memory
    mov dx, intro
    call print

    ; Verify CPUID and the timestamp counter before using either.
    pushfd
    pop eax
    mov ecx, eax
    xor eax, 0x200000
    push eax
    popfd
    pushfd
    pop eax
    push ecx
    popfd
    xor eax, ecx
    test eax, 0x200000
    jz no_tsc
    mov eax, 1
    cpuid
    test edx, 0x10
    jz no_tsc

%ifndef NEO_TEST_NO_PCI
    ; Do not touch VGA ports unless a PCI BIOS finds the intended device.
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
%endif

    ; Allocate the output buffer separately, avoiding a 64 KiB COM segment.
    mov bx, (BUFFER_BYTES + 15) / 16
    mov ah, 0x48
    int 0x21
    jc no_memory
    mov [buffer_segment], ax
    mov es, ax

    ; Create-new prevents accidental overwrite; file remains if I/O fails.
    xor cx, cx
    mov dx, filename
    mov ah, 0x5b
    int 0x21
    jc create_failed
    mov [file_handle], ax

    mov ah, 0x0f
    int 0x10
    mov [header_mode], al
    mov dx, 0x3cc
    in al, dx
    mov [header_misc], al
    mov word [status_port], 0x3ba
    test al, 1
    jz .status_selected
    mov word [status_port], 0x3da
.status_selected:
    mov ax, [status_port]
    mov [header_status_port], ax
    mov es, [buffer_segment]

    ; Save the selected graphics index and unlock GR09 temporarily.
    pushf
    cli
    mov dx, 0x3ce
    in al, dx
    mov [header_index], al
    mov al, 9
    out dx, al
    inc dx
    in al, dx
    mov [header_gr09], al
    mov al, 0x26
    out dx, al
    dec dx
    mov al, [header_index]
    out dx, al
    popf

    xor di, di
    mov cx, SAMPLE_COUNT
.sample:
    ; Restore the graphics index before allowing an interrupt.  The two
    ; status reads bracket GRa1 so transitions during the read are visible.
    pushf
    cli
    rdtsc
    mov [es:di], eax
    mov dx, [status_port]
    in al, dx
    mov [es:di + 4], al
    mov dx, 0x3ce
    in al, dx
    mov bl, al
    mov al, 0xa1
    out dx, al
    inc dx
    in al, dx
    mov [es:di + 5], al
    mov dx, [status_port]
    in al, dx
    mov [es:di + 6], al
    mov dx, 0x3ce
    mov al, bl
    out dx, al
    mov bl, [delay_state]
    mov [es:di + 7], bl
    popf
    add byte [delay_state], 73
    xor bh, bh
    shl bx, 2
    jz .delay_done
.delay:
    dec bx
    jnz .delay
.delay_done:
    add di, SAMPLE_BYTES
    loop .sample

    pushf
    cli
    mov dx, 0x3ce
    in al, dx
    mov bl, al
    mov al, 9
    out dx, al
    inc dx
    mov al, [header_gr09]
    out dx, al
    dec dx
    mov al, bl
    out dx, al
    popf

    mov bx, [file_handle]
    mov dx, header
    mov cx, header_end - header
    mov ah, 0x40
    int 0x21
    jc write_failed
    cmp ax, header_end - header
    jne write_failed
    push ds
    mov ds, [buffer_segment]
    xor dx, dx
    mov cx, BUFFER_BYTES
    mov ah, 0x40
    int 0x21
    pop ds
    jc write_failed
    cmp ax, BUFFER_BYTES
    jne write_failed
    mov bx, [file_handle]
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
no_memory:
    mov dx, memory_error
    jmp fail
no_tsc:
    mov dx, tsc_error
    jmp fail
%ifndef NEO_TEST_NO_PCI
no_device:
    mov dx, device_error
%endif
fail:
    call print
    mov ax, 0x4c01
    int 0x21
print:
    mov ah, 9
    int 0x21
    ret

intro db 'NeoMagic GRa1 capture: run in real DOS, not Windows.', 13, 10, '$'
success db 'Saved NGRCAP.BIN. Copy it for analysis.', 13, 10, '$'
tsc_error db 'ERROR: CPUID or timestamp counter unavailable.', 13, 10, '$'
%ifndef NEO_TEST_NO_PCI
device_error db 'ERROR: PCI BIOS or NeoMagic 10C8:0003 not found.', 13, 10, '$'
%endif
memory_error db 'ERROR: Cannot allocate 48 KB of DOS memory.', 13, 10, '$'
create_error db 'ERROR: Cannot create NGRCAP.BIN (already exists or disk error).', 13, 10, '$'
io_error db 'ERROR: File write or close failed; NGRCAP.BIN may be incomplete.', 13, 10, '$'
filename db 'NGRCAP.BIN', 0
buffer_segment dw 0
file_handle dw 0
status_port dw 0
delay_state db 0
header:
    db 'NGRCAP02'
    dw SAMPLE_COUNT
    dw SAMPLE_BYTES
header_status_port dw 0
header_mode db 0
header_misc db 0
header_gr09 db 0
header_index db 0
    times 14 db 0
header_end:
    times 512 db 0
stack_top:
program_end:
