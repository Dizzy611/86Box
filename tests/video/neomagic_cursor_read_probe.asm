; Read cursor registers in the current real-DOS video mode.
; nasm -f bin tests/video/neomagic_cursor_read_probe.asm -o NMCURR.COM
bits 16
cpu 386
org 0x100

start:
    push cs
    pop ds
    push cs
    pop es
    cld
    mov dx, intro
    call print
    smsw ax
    test al, 1
    jnz wrong_environment
    mov ax, 0x1600
    int 0x2f
    cmp al, 0
    je .real_dos
    cmp al, 0x80
    jne wrong_environment
.real_dos:
    mov ax, 0x4300
    int 0x2f
    cmp al, 0x80
    jne no_xms
    mov ax, 0x4310
    int 0x2f
    mov [xms_entry], bx
    mov [xms_entry + 2], es
    push cs
    pop es
    mov ah, 5
    call far [xms_entry]
    cmp ax, 1
    jne no_xms
    mov byte [xms_acquired], 1

    mov ax, 0xb101
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    cmp edx, 0x20494350
    jne no_device
    mov ax, 0xb102
    mov cx, 3
    mov dx, 0x10c8
    xor si, si
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    mov [pci_device], bx
    mov ax, 0xb109
    mov di, 4
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    test cx, 2
    jz no_device
    mov bx, [pci_device]
    mov ax, 0xb10a
    mov di, 0x10
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    test ecx, 7
    jnz no_device
    test ecx, 0x003ffff0
    jnz no_device
    and ecx, 0xffc00000
    jz no_device
    cmp ecx, 0xffc00000
    je no_device
    mov [bar], ecx

    xor cx, cx
    mov dx, filename
    mov ah, 0x5b
    int 0x21
    jc create_failed
    mov [handle], ax
    mov ah, 0x0f
    int 0x10
    mov [video_mode], al

    pushf
    cli
    push fs
    mov dx, 0x3ce
    in al, dx
    mov [old_index], al
    mov al, 9
    out dx, al
    inc dx
    in al, dx
    mov [old_lock], al
    mov al, 0x26
    out dx, al
    dec dx
    mov al, 0x11
    out dx, al
    inc dx
    in al, dx
    mov [old_gr11], al
    or al, 0x40
    out dx, al
    in al, dx
    test al, 0x40
    jz .restore
    dec dx
    mov al, 0x82
    out dx, al
    inc dx
    in al, dx
    mov [gr82], al
    dec dx
    mov al, 0x90
    out dx, al
    inc dx
    in al, dx
    mov [gr90], al

    xor eax, eax
    mov ax, cs
    shl eax, 4
    add eax, gdt
    mov [gdtr + 2], eax
    o32 sgdt [old_gdtr]
    o32 lgdt [gdtr]
    mov eax, cr0
    or al, 1
    mov cr0, eax
    jmp short $+2
    mov ax, 8
    mov fs, ax
    mov eax, cr0
    and al, 0xfe
    mov cr0, eax
    jmp short $+2
    o32 lgdt [old_gdtr]

    xor eax, eax
    mov ax, cs
    shl eax, 4
    add eax, a20_marker + 0x100000
    mov edi, eax
    mov dl, [a20_marker]
    mov byte [a20_marker], 0xa6
    mov al, [fs:edi]
    mov [a20_first], al
    mov byte [a20_marker], 0x3c
    mov al, [fs:edi]
    mov [a20_second], al
    mov [a20_marker], dl
    cmp byte [a20_first], 0xa6
    jne .a20_distinct
    cmp byte [a20_second], 0x3c
    je .restore
.a20_distinct:
    mov al, [a20_first]
    cmp al, [a20_second]
    jne .restore
    mov byte [a20_ok], 1
    mov edi, [bar]
    add edi, 0x200000
    mov eax, [fs:edi]
    mov [status], eax
    cmp al, 0xff
    je .restore
    test al, 1
    jnz .restore
    xor ecx, ecx
.bytes:
    mov al, [fs:edi + ecx + 0x100]
    mov [byte_reads + ecx], al
    inc ecx
    cmp ecx, 24
    jne .bytes
    xor ecx, ecx
.words:
    mov ax, [fs:edi + ecx + 0x100]
    mov [word_reads + ecx], ax
    add ecx, 2
    cmp ecx, 24
    jne .words
    xor ecx, ecx
.dwords:
    mov eax, [fs:edi + ecx + 0x100]
    mov [dword_reads + ecx], eax
    add ecx, 4
    cmp ecx, 24
    jne .dwords
%ifdef CURSOR_WRITE_PROBE
    ; Never enable the cursor; readback may not reveal all prior state.
    cmp byte [gr82], 0
    jne .restore
    mov byte [write_started], 1
    mov dword [fs:edi + 0x104], 320
    mov dword [fs:edi + 0x108], 240
    mov dword [fs:edi + 0x10c], 0x00ff0000
    mov dword [fs:edi + 0x110], 0x0000ffff
    mov dword [fs:edi + 0x114], 0x00000e47
    xor ecx, ecx
.written_reads:
    mov eax, [fs:edi + ecx + 0x100]
    mov [written_reads + ecx], eax
    add ecx, 4
    cmp ecx, 24
    jne .written_reads
    mov eax, [dword_reads + 4]
    mov [fs:edi + 0x104], eax
    mov eax, [dword_reads + 8]
    mov [fs:edi + 0x108], eax
    mov eax, [dword_reads + 12]
    mov [fs:edi + 0x10c], eax
    mov eax, [dword_reads + 16]
    mov [fs:edi + 0x110], eax
    mov eax, [dword_reads + 20]
    mov [fs:edi + 0x114], eax
    xor ecx, ecx
.restored_reads:
    mov eax, [fs:edi + ecx + 0x100]
    mov [restored_reads + ecx], eax
    add ecx, 4
    cmp ecx, 24
    jne .restored_reads
    mov byte [write_finished], 1
%endif
    mov byte [complete], 1
.restore:
    mov dx, 0x3ce
    mov al, 0x11
    out dx, al
    inc dx
    mov al, [old_gr11]
    out dx, al
    dec dx
    mov al, 9
    out dx, al
    inc dx
    mov al, [old_lock]
    out dx, al
    dec dx
    mov al, [old_index]
    out dx, al
    pop fs
    popf

    mov bx, [handle]
    mov dx, output
    mov cx, output_end - output
    mov ah, 0x40
    int 0x21
    jc write_failed
    cmp ax, output_end - output
    jne write_failed
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
    jc io_failed
    cmp byte [complete], 1
    jne incomplete
    mov dx, success
    jmp finish
write_failed:
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
io_failed:
    mov dx, io_error
    jmp fail
wrong_environment:
    mov dx, environment_error
    jmp fail
no_xms:
    mov dx, xms_error
    jmp fail
no_device:
    mov dx, device_error
    jmp fail
create_failed:
    mov dx, create_error
    jmp fail
incomplete:
    mov dx, incomplete_error
fail:
    mov byte [exit_code], 1
finish:
    push dx
    cmp byte [xms_acquired], 0
    je .released
    mov ah, 6
    call far [xms_entry]
    cmp ax, 1
    je .released
    mov dx, release_error
    call print
    mov byte [exit_code], 1
.released:
    pop dx
    call print
    mov ah, 0x4c
    mov al, [exit_code]
    int 0x21
print:
    mov ah, 9
    int 0x21
    ret

%ifdef CURSOR_WRITE_PROBE
intro db 'NM2093 cursor register write/read: real DOS, HIMEM, no EMM386.',13,10
      db 'Reboot after this probe; readback may not preserve prior state.',13,10,'$'
success db 'Saved NMCURW.BIN. Reboot now before using the system.',13,10,'$'
%else
intro db 'NM2093 cursor readback: real DOS with HIMEM.SYS, no EMM386.',13,10
      db 'Temporarily enables MMIO; does not write cursor registers or VRAM.',13,10,'$'
success db 'Saved NMCURR.BIN.',13,10,'$'
%endif
environment_error db 'ERROR: use real DOS, no EMM386 or Windows DOS box.',13,10,'$'
xms_error db 'ERROR: XMS A20 enable failed; load HIMEM.SYS.',13,10,'$'
device_error db 'ERROR: PCI device, memory decoding or BAR invalid.',13,10,'$'
%ifdef CURSOR_WRITE_PROBE
create_error db 'ERROR: cannot create NMCURW.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; discard NMCURW.BIN; reboot.',13,10,'$'
incomplete_error db 'INCOMPLETE: MMIO, A20, cursor or engine state unsuitable; reboot.',13,10,'$'
%else
create_error db 'ERROR: cannot create NMCURR.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; discard NMCURR.BIN.',13,10,'$'
incomplete_error db 'INCOMPLETE: MMIO unavailable, engine busy or A20 check failed.',13,10,'$'
%endif
release_error db 'ERROR: XMS A20 release failed; reboot.',13,10,'$'
%ifdef CURSOR_WRITE_PROBE
filename db 'NMCURW.BIN',0
%else
filename db 'NMCURR.BIN',0
%endif
xms_entry dd 0
xms_acquired db 0
exit_code db 0
handle dw 0
pci_device dw 0
a20_marker db 0
align 8
gdt dq 0
    dq 0x00cf92000000ffff
gdtr dw 15
    dd 0
old_gdtr times 6 db 0
output:
%ifdef CURSOR_WRITE_PROBE
    db 'NMCUW001'
%else
    db 'NMCUR001'
%endif
bar dd 0
status dd 0xffffffff
video_mode db 0
old_index db 0
old_lock db 0
old_gr11 db 0
gr82 db 0
gr90 db 0
a20_first db 0
a20_second db 0
a20_ok db 0
complete db 0
byte_reads times 24 db 0xff
word_reads times 24 db 0xff
dword_reads times 24 db 0xff
%ifdef CURSOR_WRITE_PROBE
write_started db 0
write_finished db 0
written_reads times 24 db 0xff
restored_reads times 24 db 0xff
%endif
output_end:
