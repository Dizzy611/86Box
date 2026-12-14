; Real-DOS NM2093 32x32 monochrome source offset batch comparison.
; nasm -f bin tests/video/neomagic_vram_32_offsets_probe.asm -o NM32ALL.COM
bits 16
cpu 386
org 0x100

%ifdef NM_FILLFLAGS_CAPTURE
%define NM_FILL60_CAPTURE 1
%endif

%ifdef NM_HOST16_CAPTURE
%define NM_HOST_CAPTURE 1
%elifdef NM_HOSTKEY_CAPTURE
%define NM_HOST_CAPTURE 1
%endif

%ifdef NM_HOST_CAPTURE
%define NM_LINEAR_CAPTURE 1
%elifdef NM_KEYCOPY16_CAPTURE
%define NM_LINEAR_CAPTURE 1
%elifdef NM_FILL60_CAPTURE
%define NM_LINEAR_CAPTURE 1
%endif

%ifdef NM_LINEAR_CAPTURE
%define X 0
%else
%define X 32
%endif
%define Y 610
%ifdef NM_HOST8_CAPTURE
%define PITCH 800
%define PIXEL_OFFSET (Y * PITCH + X)
%else
%define PITCH 1600
%define PIXEL_OFFSET (Y * PITCH + X * 2)
%endif
%define SOURCE_OFFSET 0x10e000
%ifdef NM_FILL60_CAPTURE
%define SOURCE_SIZE 16
%define SPARSE_ROWS 1
%define SPARSE_WIDTH 16
%elifdef NM_KEYCOPY16_CAPTURE
%define SOURCE_SIZE 32
%define SPARSE_ROWS 1
%define SPARSE_WIDTH 16
%elifdef NM_HOST_CAPTURE
%define SOURCE_SIZE 16
%define SPARSE_ROWS 1
%define SPARSE_WIDTH 16
%elifdef NM_HOSTROP_CAPTURE
%define SOURCE_SIZE 16
%define SPARSE_ROWS 1
%define SPARSE_WIDTH 16
%elifdef NM_HOST8_CAPTURE
%define SOURCE_SIZE 16
%define SPARSE_ROWS 1
%define SPARSE_WIDTH 16
%else
%define SOURCE_SIZE 512
%define SPARSE_ROWS 31
%define SPARSE_WIDTH 16
%endif
%define SPARSE_SIZE (SPARSE_ROWS * SPARSE_WIDTH)
%ifdef NM_FILLFLAGS_CAPTURE
%define ROWS 4
%define COLUMNS 600
%elifdef NM_KEYCOPY16_WIDE_CAPTURE
%define ROWS 4
%define COLUMNS 800
%elifdef NM_LINEAR_CAPTURE
%define ROWS 5
%define COLUMNS 800
%elifdef NM_WB2_CAPTURE
%define ROWS 15
%define COLUMNS 146
%elifdef NM_WBMONO_CAPTURE
%define ROWS 15
%define COLUMNS 81
%else
%define ROWS 34
%define COLUMNS 34
%endif
%define PIXELS (ROWS * COLUMNS)
%define POLL_LIMIT 65536
%ifdef NM_FILL60_CAPTURE
%define NM_STRICT_SOURCE 1
%ifdef NM_FILLFLAGS_CAPTURE
%define CAPTURE_NAME 'NMFLG.BIN'
%define CAPTURE_MAGIC 'NMFLG001'
%define CASES 7
%else
%define CAPTURE_NAME 'NMF60.BIN'
%define CAPTURE_MAGIC 'NMF60002'
%define CASES 2
%endif
%define SOURCE_PITCH 16
%define OP_CONTROL 0x620b0e40
%define OP_SIZE 16
; Also protect the likely 16-bit X/Y interpretation of the linear address.
%define ALT_OFFSET (88 * PITCH + 108 * 2)
%define ALT_ROWS 4
%define ALT_COLUMNS 16
%define ALT_PIXELS (ALT_ROWS * ALT_COLUMNS)
%elifdef NM_KEYCOPY16_CAPTURE
%define NM_STRICT_SOURCE 1
%ifdef NM_KEYCOPY16_SWAP_CAPTURE
%define CAPTURE_NAME 'NMK16S.BIN'
%define CAPTURE_MAGIC 'NMK16S01'
%define CASES 4
%elifdef NM_KEYCOPY16_WIDE_CAPTURE
%define CAPTURE_NAME 'NMK16W.BIN'
%define CAPTURE_MAGIC 'NMK16W01'
%define CASES 4
%else
%define CAPTURE_NAME 'NMK16.BIN'
%define CAPTURE_MAGIC 'NMK16001'
%define CASES 3
%endif
%define SOURCE_PITCH 16
%define OP_CONTROL 0x620b0e40
%define OP_SIZE 16
%elifdef NM_HOST8_CAPTURE
%define NM_STRICT_SOURCE 1
%ifdef NM_HOST8_FILL_CAPTURE
%define CAPTURE_NAME 'NMF8.BIN'
%define CAPTURE_MAGIC 'NMF80001'
%define CASES 8
%elifdef NM_HOST8_UNALIGNED
%define CAPTURE_NAME 'NMH8U.BIN'
%define CAPTURE_MAGIC 'NMH8U001'
%define CASES 2
%else
%define CAPTURE_NAME 'NMH8A.BIN'
%define CAPTURE_MAGIC 'NMH8A001'
%define CASES 3
%endif
%define SOURCE_PITCH 16
%define OP_CONTROL 0x620b0e40
%define OP_SIZE 16
%elifdef NM_HOSTROP_CAPTURE
%define NM_STRICT_SOURCE 1
%define CAPTURE_NAME 'NMHROP.BIN'
%define CAPTURE_MAGIC 'NMHROP01'
%define CASES 4
%define SOURCE_PITCH 16
%define OP_CONTROL 0x620b0e40
%define OP_SIZE 16
%elifdef NM_HOST16_CAPTURE
%define NM_STRICT_SOURCE 1
%define CAPTURE_NAME 'NMH16.BIN'
%define CAPTURE_MAGIC 'NMH16001'
%define CASES 2
%define SOURCE_PITCH 16
%define OP_CONTROL 0x620b0e40
%define OP_SIZE 16
%elifdef NM_HOSTKEY_CAPTURE
%define NM_STRICT_SOURCE 1
%define CAPTURE_NAME 'NMHKEY.BIN'
%define CAPTURE_MAGIC 'NMHKY001'
%define CASES 3
%define SOURCE_PITCH 16
%define OP_CONTROL 0x620b0e40
%define OP_SIZE 16
%elifdef NM_WB2_CAPTURE
%define NM_STRICT_SOURCE 1
%define CAPTURE_NAME 'NMWB2.BIN'
%define CAPTURE_MAGIC 'NMWB2001'
%define CASES 5
%define SOURCE_PITCH 24
%elifdef NM_WBMONO_CAPTURE
%define NM_STRICT_SOURCE 1
%define CAPTURE_NAME 'NMWBMON.BIN'
%define CAPTURE_MAGIC 'NMWBM001'
%define CASES 2
%define SOURCE_PITCH 16
%define OP_CONTROL 0x620c0e44
%define OP_SIZE 79
%elifdef NM_WINBENCH_CAPTURE
%define NM_STRICT_SOURCE 1
%define CAPTURE_NAME 'NMWB.BIN'
%define CAPTURE_MAGIC 'NMWBP001'
%define CASES 5
%define SOURCE_PITCH 2
%define OP_CONTROL 0x62080e40
%define OP_SIZE 8
%elifdef NM31_CAPTURE
%define NM_STRICT_SOURCE 1
%define CAPTURE_NAME 'NM31BIT.BIN'
%define CAPTURE_MAGIC 'NM31B001'
%define CASES 2
%define SOURCE_PITCH 4
%define OP_CONTROL 0x620b0e40
%define OP_SIZE 31
%elifdef NM20_CAPTURE
%define NM_STRICT_SOURCE 1
%define CAPTURE_NAME 'NM20BIT.BIN'
%define CAPTURE_MAGIC 'NM20B001'
%define CASES 2
%define SOURCE_PITCH 3
%define OP_CONTROL 0x62080e40
%define OP_SIZE 20
%else
%define CAPTURE_NAME 'NM32ALL.BIN'
%define CAPTURE_MAGIC 'NM32A001'
%define CASES 7
%define SOURCE_PITCH 4
%define OP_CONTROL 0x620b0e40
%define OP_SIZE 32
%endif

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
    mov ah, 0x0f
    int 0x10
    cmp al, 3
    jne wrong_environment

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
    mov ah, 7
    call far [xms_entry]
    mov [xms_before], ax
    mov ah, 5
    call far [xms_entry]
    cmp ax, 1
    jne no_xms
    mov byte [xms_acquired], 1
    mov ah, 7
    call far [xms_entry]
    mov [xms_after], ax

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
    and cx, 7
    cmp cx, 3
    jne no_device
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
    mov ax, 0x4f01
%ifdef NM_HOST8_CAPTURE
    mov cx, 0x103
%else
    mov cx, 0x114
%endif
    mov di, mode_info
    int 0x10
    cmp ax, 0x004f
    jne write_capture
    mov ax, [mode_info]
    and ax, 0x11
    cmp ax, 0x11
    jne write_capture
    cmp word [mode_info + 16], PITCH
    jne write_capture
    cmp word [mode_info + 18], 800
    jne write_capture
    cmp word [mode_info + 20], 600
    jne write_capture
%ifdef NM_HOST8_CAPTURE
    cmp byte [mode_info + 25], 8
    jne write_capture
    cmp byte [mode_info + 27], 4
    jne write_capture
%else
    cmp byte [mode_info + 25], 16
    jne write_capture
    cmp byte [mode_info + 27], 6
    jne write_capture
    cmp word [mode_info + 31], 0x0b05
    jne write_capture
    cmp word [mode_info + 33], 0x0506
    jne write_capture
    cmp word [mode_info + 35], 0x0005
    jne write_capture
%endif
    mov byte [mode_set], 1
    mov ax, 0x4f02
%ifdef NM_HOST8_CAPTURE
    mov bx, 0x103
%else
    mov bx, 0x114
%endif
    int 0x10
    cmp ax, 0x004f
    jne write_capture

    mov bx, [pci_device]
    mov ax, 0xb109
    mov di, 4
    int 0x1a
    jc write_capture
    cmp ah, 0
    jne write_capture
    and cx, 7
    cmp cx, 3
    jne write_capture
    mov bx, [pci_device]
    mov ax, 0xb10a
    mov di, 0x10
    int 0x1a
    jc write_capture
    cmp ah, 0
    jne write_capture
    and ecx, 0xfffffff0
    cmp ecx, [bar]
    jne write_capture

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
    or al, 0xc0
    out dx, al
    in al, dx
    and al, 0xc0
    cmp al, 0xc0
    jne restore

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

    ; Require two samples inconsistent with the low-memory marker.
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
    je restore
.a20_distinct:
    mov al, [a20_first]
    cmp al, [a20_second]
    jne restore
    mov byte [a20_verified], 1

    mov edi, [bar]
    add edi, 0x200000
    mov eax, [fs:edi]
    mov [initial_status], eax
    test al, 1
    jnz restore
    cmp al, 0xff
    je restore

    mov ebx, [bar]
    add ebx, PIXEL_OFFSET
    mov si, original
    call read_pixels
%ifdef NM_FILL60_CAPTURE
    mov si, alt_original
    call read_alt
%endif
    mov byte [saved], 1
    mov si, seed
    call write_pixels
    mov si, baseline
    call read_pixels
    mov si, baseline
    mov dx, 0x1234
    call all_equal
    jne restore_pixels
%ifdef NM_HOST8_CAPTURE
    mov dword [fs:edi + 0x0c], 0x00005a5a
    mov dword [fs:edi + 0x04], 0x620c0d08
%else
    mov dword [fs:edi + 0x0c], 0x0000f800
    mov dword [fs:edi + 0x04], 0x620c0e08
%endif
    mov dword [fs:edi + 0x2c], (Y << 16) | X
%ifdef NM_HOST8_CAPTURE
    mov dword [fs:edi + 0x30], (ROWS << 16) | (COLUMNS * 2)
%else
    mov dword [fs:edi + 0x30], (ROWS << 16) | COLUMNS
%endif
    call wait_quiescent
    mov [baseline_status], eax
    jc timeout
    mov si, baseline
    call read_pixels
    mov si, baseline
%ifdef NM_HOST8_CAPTURE
    mov dx, 0x5a5a
%else
    mov dx, 0xf800
%endif
    call all_equal
    jne restore_pixels
    mov byte [baseline_ok], 1

    mov si, seed
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, restored
    mov dx, 0x1234
    call all_equal
    jne restore_pixels
    mov esi, [bar]
    add esi, SOURCE_OFFSET
    xor ecx, ecx
.save_source:
    mov al, [fs:esi + ecx]
    mov [source_original + ecx], al
    mov al, [source_seed + ecx]
    mov [fs:esi + ecx], al
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .save_source
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    xor edx, edx
.save_sparse_row:
    xor ecx, ecx
.save_sparse_byte:
    mov al, [fs:ebp + ecx]
    mov [sparse_original + edx], al
    mov al, [sparse_seed + edx]
    mov [fs:ebp + ecx], al
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .save_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .save_sparse_row
    mov byte [source_saved], 1
    xor ecx, ecx
.verify_source:
    mov al, [source_seed + ecx]
    cmp al, [fs:esi + ecx]
    jne restore_source
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .verify_source
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    xor edx, edx
.verify_sparse_row:
    xor ecx, ecx
.verify_sparse_byte:
    mov al, [sparse_seed + edx]
    cmp al, [fs:ebp + ecx]
    jne restore_source
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .verify_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .verify_sparse_row
    mov byte [source_verified], 1
    mov word [fs:edi + 0x16], 0x0640
    mov word [fs:edi + 0x14], SOURCE_PITCH
.next_case:
    movzx ax, byte [case_index]
    movzx eax, ax
%ifdef NM_WBMONO_CAPTURE
    imul eax, eax, 7
%elifdef NM_WINBENCH_CAPTURE
    mov eax, 0x16
%elifdef NM31_CAPTURE
    mov eax, 1
%elifdef NM20_CAPTURE
    imul eax, eax, 0x14
%else
    shl eax, 4
%endif
    mov [command_offset], eax
    movzx ax, byte [case_index]
    imul bx, ax, 12
    add bx, status_cases
    mov [status_ptr], bx
    imul bx, ax, PIXELS * 2
    add bx, result_cases
    mov [result_ptr], bx
    imul bx, ax, SOURCE_SIZE
    add bx, source_after_cases
    mov [source_ptr], bx
    imul bx, ax, SPARSE_SIZE
    add bx, sparse_after_cases
    mov [sparse_ptr], bx
%ifdef NM_FILL60_CAPTURE
    imul bx, ax, ALT_PIXELS * 2
    add bx, alt_cases
    mov [alt_ptr], bx
%endif
%ifdef NM_FILLFLAGS_CAPTURE
    imul bx, ax, 18
    add bx, pre_cases
    mov [pre_ptr], bx
%endif
    mov ebx, [bar]
    add ebx, PIXEL_OFFSET
    call run_transfer
    jc timeout
    push ds
    pop es
    push edi
    mov si, source_seed
    mov di, [source_ptr]
    mov cx, SOURCE_SIZE
    repe cmpsb
    jne .source_changed
    mov si, sparse_seed
    mov di, [sparse_ptr]
    mov cx, SPARSE_SIZE
    repe cmpsb
    jne .source_changed
    pop edi
%ifdef NM_FILLFLAGS_CAPTURE
    cmp byte [guard_changed], 0
    jne restore_source
%endif
    inc byte [case_index]
    cmp byte [case_index], CASES
    jb .next_case
    jmp restore_source
.source_changed:
    pop edi
%ifdef NM_STRICT_SOURCE
    mov byte [source_verified], 0
%endif
    jmp restore_source

run_transfer:
    mov si, seed
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, restored
    mov dx, 0x1234
    call all_equal
    jne .failed
%ifdef NM_FILL60_CAPTURE
%ifdef NM_FILLFLAGS_CAPTURE
    jmp .fillflags
%else
    jmp .fill60
%endif
%elifdef NM_KEYCOPY16_CAPTURE
    jmp .keycopy16
%elifdef NM_HOST_CAPTURE
    jmp .host_key
%elifdef NM_HOSTROP_CAPTURE
    jmp .host_rop
%elifdef NM_HOST8_CAPTURE
    jmp .host8
%elifdef NM_WINBENCH_CAPTURE
    cmp byte [case_index], 0
    jne .linear
%endif
%ifdef NM_FILL60_CAPTURE
%ifdef NM_FILLFLAGS_CAPTURE
.fillflags:
    mov byte [alt_restored], 0
    mov dword [fs:edi + 0x0c], 0x0000f800
    mov dword [fs:edi + 0x04], 0x620c0e08
    mov dword [fs:edi + 0x2c], (Y << 16) | X
    mov dword [fs:edi + 0x30], (1 << 16) | 1
    call wait_quiescent
    jc .failed
    mov si, seed
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, restored
    mov dx, 0x1234
    call all_equal
    jne .failed
    mov dword [fs:edi + 0x14], 0x06400010
    mov dword [fs:edi + 0x0c], 0x00005aa5
    mov dword [fs:edi + 0x2c], ((Y + 1) * PITCH + 16)
    movzx eax, byte [case_index]
    inc eax
    shl eax, 20
    or eax, 0x600c0a08
    mov [fs:edi + 0x04], eax
    mov dword [fs:edi + 0x2c], ((Y + 1) * PITCH + 16)
    inc byte [transfer_started]
    mov si, [pre_ptr]
    mov eax, [fs:edi]
    mov [si], eax
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    mov si, restored
    call read_pixels
    push ebx
    mov si, restored
    mov cx, PIXELS
    xor bx, bx
.pre_count:
    cmp word [si], 0x1234
    je .pre_next
    inc bx
.pre_next:
    add si, 2
    loop .pre_count
    mov si, [pre_ptr]
    mov [si + 12], bx
    mov ax, [restored + (COLUMNS + 8) * 2]
    mov [si + 16], ax
    mov si, alt_check
    call read_alt
    mov si, alt_original
    mov bx, alt_check
    mov cx, ALT_PIXELS
    xor dx, dx
.pre_alt_count:
    mov ax, [bx]
    cmp [si], ax
    je .pre_alt_next
    inc dx
.pre_alt_next:
    add si, 2
    add bx, 2
    loop .pre_alt_count
    mov si, [pre_ptr]
    mov [si + 14], dx
    cmp word [si + 12], 1
    ja .pre_guard_failed
    cmp dx, 1
    ja .pre_guard_failed
    cmp word [si + 12], 0
    je .pre_check_alt
    cmp dx, 0
    jne .pre_guard_failed
    cmp word [si + 16], 0x1234
    je .pre_guard_failed
.pre_check_alt:
    cmp dx, 0
    je .pre_guard_ok
    mov ax, [alt_check + (ALT_COLUMNS + 4) * 2]
    cmp ax, [alt_original + (ALT_COLUMNS + 4) * 2]
    je .pre_guard_failed
.pre_guard_ok:
    pop ebx
    mov si, seed
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, restored
    mov dx, 0x1234
    call all_equal
    jne .failed
    call restore_alt
    jc .failed
    mov byte [alt_restored], 0
    mov dword [fs:edi + 0x30], (2 << 16) | 4
    mov si, [status_ptr]
    mov eax, [fs:edi]
    mov [si], eax
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    jmp .capture
.pre_guard_failed:
    mov byte [guard_changed], 1
    pop ebx
    jmp .failed
%else
.fill60:
    mov byte [alt_restored], 0
    ; Prime a one-pixel extent while the known coordinate-fill command is active.
    mov dword [fs:edi + 0x0c], 0x0000f800
    mov dword [fs:edi + 0x04], 0x620c0e08
    mov dword [fs:edi + 0x2c], (Y << 16) | X
    mov dword [fs:edi + 0x30], (1 << 16) | 1
    call wait_quiescent
    jc .failed
    mov si, seed
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, restored
    mov dx, 0x1234
    call all_equal
    jne .failed
    mov dword [fs:edi + 0x14], 0x06400010
    mov dword [fs:edi + 0x0c], 0x00005aa5
    mov dword [fs:edi + 0x04], 0x600c0a08
    mov dword [fs:edi + 0x2c], ((Y + 1) * PITCH + 16)
    inc byte [transfer_started]
    mov si, [status_ptr]
    mov eax, [fs:edi]
    mov [si], eax
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    cmp byte [case_index], 0
    je .capture
    mov dword [fs:edi + 0x30], (2 << 16) | 4
    mov eax, [fs:edi]
    mov [si], eax
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    jmp .capture
%endif
%endif
%ifdef NM_HOST_CAPTURE
.host_key:
    mov dword [fs:edi + 0x14], 0x06400010
%ifdef NM_HOST16_CAPTURE
    mov eax, 0x700c0a80
%else
    mov eax, 0x700c0980
    cmp byte [case_index], 0
    je .host_control_ready
    or eax, 4
.host_control_ready:
%endif
    mov [fs:edi + 0x04], eax
    xor eax, eax
%ifndef NM_HOST16_CAPTURE
    cmp byte [case_index], 2
    jne .host_key_ready
    mov eax, 0x8b8b
.host_key_ready:
%endif
    mov word [fs:edi + 0x08], ax
    mov dword [fs:edi + 0x20], 0
    mov dword [fs:edi + 0x24], 0
%ifdef NM_HOST16_CAPTURE
    mov eax, (3 << 16) | 4
    cmp byte [case_index], 0
    je .host_extent_ready
    mov eax, (2 << 16) | 5
.host_extent_ready:
    mov [fs:edi + 0x30], eax
%else
    mov dword [fs:edi + 0x30], (4 << 16) | 16
%endif
    mov dword [fs:edi + 0x2c], ((Y + 1) * PITCH + 16)
    inc byte [transfer_started]
    mov si, [status_ptr]
    mov ecx, POLL_LIMIT
.host_wait_active:
    mov eax, [fs:edi]
    mov [si], eax
    test al, 1
    jnz .host_active
    dec ecx
    jnz .host_wait_active
    jmp .failed
.host_active:
    xor ecx, ecx
.host_send:
    mov eax, [host_data + ecx]
    mov [fs:edi + 0x100000 + ecx], eax
    add ecx, 4
%ifdef NM_HOST16_CAPTURE
    mov edx, 24
    cmp byte [case_index], 0
    je .host_length_ready
    mov edx, 20
.host_length_ready:
    cmp ecx, edx
%else
    cmp ecx, 64
%endif
    je .host_submitted
    mov eax, [fs:edi]
    test al, 1
    jz .failed
    jmp .host_send
.host_submitted:
    mov si, [status_ptr]
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    jmp .capture
%endif
%ifdef NM_HOST8_CAPTURE
.host8:
    mov dword [fs:edi + 0x14], 0x03200002
%ifdef NM_HOST8_FILL_CAPTURE
    mov eax, 0x620c0d08
    cmp byte [case_index], 4
    jb .host8_fill_control
    mov eax, 0x62060d08
.host8_fill_control:
    mov [fs:edi + 0x04], eax
    mov dword [fs:edi + 0x0c], 0x36c35aa5
    mov dword [fs:edi + 0x18], 0
    mov dword [fs:edi + 0x1c], (800 << 16) | 800
    mov dword [fs:edi + 0x20], 0
    mov dword [fs:edi + 0x24], 0
    movzx eax, byte [case_index]
    and eax, 3
    add eax, X + 4
    or eax, (Y + 1) << 16
    mov [fs:edi + 0x2c], eax
    mov dword [fs:edi + 0x30], (2 << 16) | 8
    inc byte [transfer_started]
    mov si, [status_ptr]
    mov eax, [fs:edi]
    mov [si], eax
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    jmp .capture
%else
    mov eax, 0x620c0d80
%ifndef NM_HOST8_UNALIGNED
    cmp byte [case_index], 1
    jne .host8_control_ready
    mov eax, 0x62060d80
.host8_control_ready:
    cmp byte [case_index], 2
    jne .host8_submit
    mov eax, 0x62060d08
.host8_submit:
%endif
    mov [fs:edi + 0x04], eax
    mov dword [fs:edi + 0x0c], 0x00005aa5
    mov dword [fs:edi + 0x18], 0
    mov dword [fs:edi + 0x1c], (800 << 16) | 800
    mov dword [fs:edi + 0x20], 0
    mov dword [fs:edi + 0x24], 0
    mov dword [fs:edi + 0x2c], ((Y + 1) << 16) | (X + 1)
%ifdef NM_HOST8_UNALIGNED
    mov eax, (2 << 16) | 6
%else
    mov eax, (2 << 16) | 8
%endif
    mov [fs:edi + 0x30], eax
    inc byte [transfer_started]
    mov si, [status_ptr]
%ifndef NM_HOST8_UNALIGNED
    cmp byte [case_index], 2
    je .host8_fill
%endif
    mov ecx, POLL_LIMIT
.host8_wait_active:
    mov eax, [fs:edi]
    mov [si], eax
    test al, 1
    jnz .host8_active
    dec ecx
    jnz .host8_wait_active
    jmp .failed
.host8_active:
    xor ecx, ecx
.host8_send:
    mov eax, [host_data + ecx]
    mov edx, ecx
    and edx, 7
%ifdef NM_HOST8_UNALIGNED
    cmp byte [case_index], 1
    jne .host8_write
    cmp ecx, 12
    jne .host8_write
    xor edx, edx
.host8_write:
%endif
    mov [fs:edi + 0x100000 + edx], eax
    add ecx, 4
    cmp ecx, 16
    je .host8_submitted
    mov eax, [fs:edi]
    test al, 1
    jz .failed
    jmp .host8_send
%ifndef NM_HOST8_UNALIGNED
.host8_fill:
    mov eax, [fs:edi]
    mov [si], eax
%endif
.host8_submitted:
    mov si, [status_ptr]
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    jmp .capture
%endif
%endif
%ifdef NM_HOSTROP_CAPTURE
.host_rop:
    mov dword [fs:edi + 0x14], 0x06400002
    mov eax, 0x620c0e80
    cmp byte [case_index], 0
    je .host_rop_control_ready
    mov eax, 0x62080e80
    cmp byte [case_index], 3
    jne .host_rop_control_ready
    mov eax, 0x62060e80
.host_rop_control_ready:
    mov [fs:edi + 0x04], eax
    mov dword [fs:edi + 0x18], 0
    mov dword [fs:edi + 0x1c], (800 << 16) | 800
    cmp byte [case_index], 2
    jne .host_rop_clip_ready
    mov dword [fs:edi + 0x18], ((Y + 2) << 16) | (X + 2)
    mov dword [fs:edi + 0x1c], ((Y + 3) << 16) | (X + 4)
.host_rop_clip_ready:
    mov dword [fs:edi + 0x20], 0
    mov dword [fs:edi + 0x24], 0
    mov dword [fs:edi + 0x2c], ((Y + 1) << 16) | (X + 1)
    mov dword [fs:edi + 0x30], (2 << 16) | 4
    inc byte [transfer_started]
    mov si, [status_ptr]
    mov ecx, POLL_LIMIT
.host_rop_wait_active:
    mov eax, [fs:edi]
    mov [si], eax
    test al, 1
    jnz .host_rop_active
    dec ecx
    jnz .host_rop_wait_active
    jmp .failed
.host_rop_active:
    xor ecx, ecx
.host_rop_send:
    mov eax, [host_data + ecx]
    mov edx, ecx
    and edx, 7
    mov [fs:edi + 0x100000 + edx], eax
    add ecx, 4
    cmp ecx, 16
    je .host_rop_submitted
    mov eax, [fs:edi]
    test al, 1
    jz .failed
    jmp .host_rop_send
.host_rop_submitted:
    mov si, [status_ptr]
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    jmp .capture
%endif
%ifdef NM_KEYCOPY16_CAPTURE
.keycopy16:
    mov dword [fs:edi + 0x14], 0x06400010
%ifdef NM_KEYCOPY16_SWAP_CAPTURE
    mov eax, 0x700c0a00
    cmp byte [case_index], 0
    je .copy_control_ready
    or eax, 4
.copy_control_ready:
%elifdef NM_KEYCOPY16_WIDE_CAPTURE
    mov eax, 0x700c0a04
%else
    mov eax, 0x700c0a00
    cmp byte [case_index], 0
    je .copy_control_ready
    or eax, 4
.copy_control_ready:
%endif
    mov [fs:edi + 0x04], eax
%ifdef NM_KEYCOPY16_SWAP_CAPTURE
    xor ax, ax
    cmp byte [case_index], 2
    jb .copy_key_written
    mov ax, 0x5a3c
    je .copy_key_written
    mov ax, 0x3c5a
.copy_key_written:
    mov word [fs:edi + 0x08], ax
%elifdef NM_KEYCOPY16_WIDE_CAPTURE
    cmp byte [case_index], 0
    je .copy_zero_key
    cmp byte [case_index], 1
    je .copy_word_key
    cmp byte [case_index], 2
    je .copy_dword_key
    mov dword [fs:edi + 0x08], 0x5a3c5a3c
    jmp .copy_key_written
.copy_dword_key:
    mov dword [fs:edi + 0x08], 0x00005a3c
    jmp .copy_key_written
.copy_word_key:
    mov word [fs:edi + 0x08], 0x5a3c
    jmp .copy_key_written
.copy_zero_key:
    mov word [fs:edi + 0x08], 0
.copy_key_written:
%else
    xor eax, eax
    cmp byte [case_index], 2
    jne .copy_key_ready
    mov eax, 0x5a3c
.copy_key_ready:
    mov word [fs:edi + 0x08], ax
%endif
    mov dword [fs:edi + 0x20], 0
    mov dword [fs:edi + 0x24], SOURCE_OFFSET
    mov dword [fs:edi + 0x30], (2 << 16) | 8
    mov dword [fs:edi + 0x2c], ((Y + 1) * PITCH + 16)
    inc byte [transfer_started]
    mov si, [status_ptr]
    mov eax, [fs:edi]
    mov [si], eax
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
    jmp .capture
%endif
%ifdef NM_WB2_CAPTURE
    push ebx
    movzx bx, byte [case_index]
    shl bx, 2
    mov eax, [wb2_pitch + bx]
    mov [fs:edi + 0x14], eax
    mov eax, [wb2_fg + bx]
    mov [fs:edi + 0x0c], eax
    mov eax, [wb2_bg + bx]
    mov [fs:edi + 0x10], eax
    mov eax, [wb2_control + bx]
    mov [fs:edi + 0x04], eax
    mov eax, [wb2_offset + bx]
    mov [fs:edi + 0x20], eax
    mov dword [fs:edi + 0x24], SOURCE_OFFSET + 1
    mov dword [fs:edi + 0x2c], ((Y + 1) << 16) | (X + 1)
    mov eax, [wb2_extent + bx]
    mov [fs:edi + 0x30], eax
    pop ebx
%else
    mov dword [fs:edi + 0x0c], 0x0000ffff
%ifdef NM_WBMONO_CAPTURE
    mov dword [fs:edi + 0x10], 0x0000000f
%else
    mov dword [fs:edi + 0x10], 0
%endif
    mov dword [fs:edi + 0x04], OP_CONTROL
    mov eax, [command_offset]
    mov [fs:edi + 0x20], eax
%ifdef NM_WBMONO_CAPTURE
    mov dword [fs:edi + 0x24], SOURCE_OFFSET + 1
%else
    mov dword [fs:edi + 0x24], SOURCE_OFFSET
%endif
    mov dword [fs:edi + 0x2c], ((Y + 1) << 16) | (X + 1)
%ifdef NM_WINBENCH_CAPTURE
    mov dword [fs:edi + 0x30], (5 << 16) | OP_SIZE
    jmp .submitted
.linear:
    mov word [fs:edi + 0x14], 0x00a4
    mov eax, 0x700c0900
    cmp byte [case_index], 1
    jne .not_fill
    mov dword [fs:edi + 0x0c], 0x00005a5a
    mov eax, 0x700c0908
.not_fill:
    cmp byte [case_index], 3
    jb .control_ready
    mov eax, 0x700c0904
.control_ready:
    mov [fs:edi + 0x04], eax
    mov dword [fs:edi + 0x24], SOURCE_OFFSET
    mov byte [fs:edi + 0x20], 0
    mov ax, 0
    cmp byte [case_index], 4
    jne .key_ready
    mov ax, 0x8b8b
.key_ready:
    mov [fs:edi + 0x08], ax
    mov dword [fs:edi + 0x30], (1 << 16) | 17
    mov word [fs:edi + 0x16], 0x0280
    mov dword [fs:edi + 0x2c], ((Y + 1) * PITCH + (X + 1) * 2)
.submitted:
%elifdef NM_WBMONO_CAPTURE
    mov dword [fs:edi + 0x30], (13 << 16) | OP_SIZE
%elifdef NM31_CAPTURE
    mov eax, (11 << 16) | OP_SIZE
    cmp byte [case_index], 0
    je .extent_ready
    mov eax, (32 << 16) | OP_SIZE
.extent_ready:
    mov [fs:edi + 0x30], eax
%else
    mov dword [fs:edi + 0x30], (OP_SIZE << 16) | OP_SIZE
%endif
%endif
    inc byte [transfer_started]
    mov si, [status_ptr]
    mov eax, [fs:edi]
    mov [si], eax
    call wait_quiescent
    mov [si + 4], eax
    mov [si + 8], ecx
    jc .failed
.capture:
    mov si, [result_ptr]
    call read_pixels
%ifdef NM_FILL60_CAPTURE
    mov si, [alt_ptr]
    call read_alt
    call restore_alt
    jc .failed
%endif
    mov esi, [bar]
    add esi, SOURCE_OFFSET
    movzx ebp, word [source_ptr]
    xor ecx, ecx
.capture_source:
    mov al, [fs:esi + ecx]
    mov [ds:ebp + ecx], al
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .capture_source
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    movzx esi, word [sparse_ptr]
    xor edx, edx
.capture_sparse_row:
    xor ecx, ecx
.capture_sparse_byte:
    mov al, [fs:ebp + ecx]
    mov [esi + edx], al
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .capture_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .capture_sparse_row
    inc byte [transfer_complete]
%ifdef NM_FILLFLAGS_CAPTURE
    push ebx
    push edi
    mov si, [result_ptr]
    xor bx, bx
    mov cx, PIXELS
.check_result_guard:
    cmp bx, COLUMNS + 8
    jb .check_result_value
    cmp bx, COLUMNS + 12
    jb .result_next
    cmp bx, 2 * COLUMNS + 8
    jb .check_result_value
    cmp bx, 2 * COLUMNS + 12
    jb .result_next
.check_result_value:
    cmp word [si], 0x1234
    je .result_next
    mov byte [guard_changed], 1
.result_next:
    add si, 2
    inc bx
    loop .check_result_guard
    mov si, [alt_ptr]
    mov di, alt_original
    xor bx, bx
    mov cx, ALT_PIXELS
.check_alt_guard:
    cmp bx, ALT_COLUMNS + 4
    jb .check_alt_value
    cmp bx, ALT_COLUMNS + 8
    jb .alt_next
    cmp bx, 2 * ALT_COLUMNS + 4
    jb .check_alt_value
    cmp bx, 2 * ALT_COLUMNS + 8
    jb .alt_next
.check_alt_value:
    mov ax, [di]
    cmp [si], ax
    je .alt_next
    mov byte [guard_changed], 1
.alt_next:
    add si, 2
    add di, 2
    inc bx
    loop .check_alt_guard
    pop edi
    pop ebx
%endif
    clc
    ret
.failed:
    stc
    ret
restore_source:
    mov esi, [bar]
    add esi, SOURCE_OFFSET
    xor ecx, ecx
.restore_source:
    mov al, [source_original + ecx]
    mov [fs:esi + ecx], al
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .restore_source
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    xor edx, edx
.restore_sparse_row:
    xor ecx, ecx
.restore_sparse_byte:
    mov al, [sparse_original + edx]
    mov [fs:ebp + ecx], al
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .restore_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .restore_sparse_row
    xor ecx, ecx
.check_source:
    mov al, [source_original + ecx]
    cmp al, [fs:esi + ecx]
    jne restore_pixels
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .check_source
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    xor edx, edx
.check_sparse_row:
    xor ecx, ecx
.check_sparse_byte:
    mov al, [sparse_original + edx]
    cmp al, [fs:ebp + ecx]
    jne restore_pixels
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .check_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .check_sparse_row
    mov byte [source_restored], 1
    jmp restore_pixels
timeout:
    mov byte [reboot_needed], 1
    jmp restore
restore_pixels:
    mov si, original
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, original
    mov di, restored
    mov cx, PIXELS
    repe cmpsw
    jne restore
    mov byte [pixels_restored], 1
%ifdef NM_FILL60_CAPTURE
    call restore_alt
    jc restore
%endif
restore:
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

write_capture:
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
    cmp byte [reboot_needed], 0
    jne reboot_exit
    call restore_text
    cmp byte [baseline_ok], 1
    jne incomplete
%ifdef NM_STRICT_SOURCE
    cmp byte [source_verified], 1
    jne incomplete
%endif
    cmp byte [transfer_complete], CASES
    jne incomplete
    cmp byte [pixels_restored], 1
    jne incomplete
    cmp byte [source_restored], 1
    jne incomplete
%ifdef NM_FILL60_CAPTURE
    cmp byte [alt_restored], 1
    jne incomplete
%endif
%ifdef NM_FILLFLAGS_CAPTURE
    cmp byte [guard_changed], 0
    jne incomplete
%endif
    mov dx, success
    jmp finish

read_pixels:
    mov edx, ROWS
.row:
    xor ecx, ecx
.column:
    mov ax, [fs:ebx + ecx]
    mov [si], ax
    add si, 2
    add ecx, 2
    cmp ecx, COLUMNS * 2
    jne .column
    add ebx, PITCH
    dec edx
    jnz .row
    sub ebx, PITCH * ROWS
    ret
write_pixels:
    mov edx, ROWS
.row:
    xor ecx, ecx
.column:
    mov ax, [si]
    mov [fs:ebx + ecx], ax
    add si, 2
    add ecx, 2
    cmp ecx, COLUMNS * 2
    jne .column
    add ebx, PITCH
    dec edx
    jnz .row
    sub ebx, PITCH * ROWS
    ret
all_equal:
    mov cx, PIXELS
.loop:
    cmp [si], dx
    jne .done
    add si, 2
    loop .loop
    cmp cx, 0
.done:
    ret
%ifdef NM_FILL60_CAPTURE
read_alt:
    push ebx
    mov ebx, [bar]
    add ebx, ALT_OFFSET
    mov edx, ALT_ROWS
.row:
    xor ecx, ecx
.column:
    mov ax, [fs:ebx + ecx]
    mov [si], ax
    add si, 2
    add ecx, 2
    cmp ecx, ALT_COLUMNS * 2
    jne .column
    add ebx, PITCH
    dec edx
    jnz .row
    pop ebx
    ret
restore_alt:
    push edi
    push es
    push ds
    pop es
    push ebx
    mov ebx, [bar]
    add ebx, ALT_OFFSET
    mov si, alt_original
    mov edx, ALT_ROWS
.row:
    xor ecx, ecx
.column:
    mov ax, [si]
    mov [fs:ebx + ecx], ax
    add si, 2
    add ecx, 2
    cmp ecx, ALT_COLUMNS * 2
    jne .column
    add ebx, PITCH
    dec edx
    jnz .row
    pop ebx
    mov si, alt_check
    call read_alt
    mov si, alt_original
    mov di, alt_check
    mov cx, ALT_PIXELS
    repe cmpsw
    jne .failed
    mov byte [alt_restored], 1
    pop es
    pop edi
    clc
    ret
.failed:
    mov byte [alt_restored], 0
    pop es
    pop edi
    stc
    ret
%endif
wait_idle:
    mov ecx, POLL_LIMIT
.loop:
    mov eax, [fs:edi]
    test al, 1
    jz .done
    dec ecx
    jnz .loop
    stc
.done:
    ret
wait_quiescent:
    mov ecx, POLL_LIMIT
    xor edx, edx
.loop:
    mov eax, [fs:edi]
    test al, 1
    jnz .not_idle
    cmp ah, [initial_status + 1]
    jne .not_idle
    inc edx
    cmp edx, 16
    je .done
    jmp .next
.not_idle:
    xor edx, edx
.next:
    dec ecx
    jnz .loop
    stc
    ret
.done:
    clc
    ret
restore_text:
    cmp byte [mode_set], 0
    je .done
    mov ax, 3
    int 0x10
.done:
    ret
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
write_failed:
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
io_failed:
    cmp byte [reboot_needed], 0
    jne reboot_exit
    call restore_text
    mov dx, io_error
    jmp fail
incomplete:
    mov dx, incomplete_error
fail:
    mov byte [exit_code], 1
finish:
    push dx
    call release_xms
    pop dx
    call print
    mov ah, 0x4c
    mov al, [exit_code]
    int 0x21
reboot_exit:
    mov dx, timeout_error
    call print
    call release_xms
    mov ax, 0x4c01
    int 0x21
release_xms:
    cmp byte [xms_acquired], 0
    je .done
    mov ah, 6
    call far [xms_entry]
    cmp ax, 1
    je .done
    mov dx, release_error
    call print
    mov byte [exit_code], 1
.done:
    ret
print:
    mov ah, 9
    int 0x21
    ret

intro db 'NM2093 VRAM blit probe: real DOS with HIMEM.SYS, no EMM386.',13,10
      db 'If DOS prompt does not return within 60 seconds, power off.',13,10,'$'
success db 'Saved ', CAPTURE_NAME, '. Reboot now before using the system.',13,10,'$'
environment_error db 'ERROR: use real DOS, no EMM386/Windows, text mode 03.',13,10,'$'
xms_error db 'ERROR: XMS A20 enable failed; load HIMEM.SYS.',13,10,'$'
device_error db 'ERROR: PCI device, decoding, bus master or BAR invalid.',13,10,'$'
create_error db 'ERROR: cannot create ', CAPTURE_NAME, '; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; discard ', CAPTURE_NAME, '; reboot.',13,10,'$'
release_error db 'ERROR: XMS A20 release failed; reboot.',13,10,'$'
incomplete_error db 'INCOMPLETE: capture saved; reboot before using the system.',13,10,'$'
timeout_error db 'INCOMPLETE: engine may be busy. Power OFF, then restart.',13,10
              db 'The capture may be partial; do not rerun without moving it.',13,10,'$'
filename db CAPTURE_NAME,0
xms_entry dd 0
xms_acquired db 0
exit_code db 0
handle dw 0
pci_device dw 0
old_index db 0
old_lock db 0
old_gr11 db 0
mode_set db 0
align 4
gdtr dw gdt_end - gdt - 1
     dd 0
old_gdtr dw 0
         dd 0
gdt dq 0
    dq 0x00cf92000000ffff
gdt_end:
a20_marker db 0x59
%ifdef NM_HOST8_CAPTURE
host_data db 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef
          db 0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe
%elifdef NM_HOSTROP_CAPTURE
host_data:
    dw 0x0000, 0xffff, 0x5555, 0xaaaa
    dw 0x0f0f, 0xf0f0, 0x3333, 0xcccc
%elifdef NM_HOST16_CAPTURE
host_data:
%assign i 0
%rep 24
    db ((i * 43 + 29) ^ (i * 7)) & 0xff
%assign i i+1
%endrep
%elifdef NM_HOSTKEY_CAPTURE
host_data:
%assign i 0
%rep 64
%if i % 7 = 0
    db 0
%elif i % 11 = 1
    db 0x8b
%else
    db ((i * 43 + 29) ^ (i * 7)) & 0xff
%endif
%assign i i+1
%endrep
%endif
%ifdef NM_WB2_CAPTURE
wb2_pitch dd 0x06400018, 0x06400018, 0x06400010, 0x06400008, 0x0640000c
wb2_fg dd 0xffff, 0xffff, 0xbdf7, 0, 0
wb2_bg dd 0x000f, 0x000f, 0x7bef, 0xbdf7, 0xbdf7
wb2_control dd 0x620c0e44, 0x620c0e44, 0x620c0e44, 0x620c0e40, 0x620c0e40
wb2_offset dd 5, 4, 7, 6, 6
wb2_extent dd (13 << 16) | 144, (13 << 16) | 144, (13 << 16) | 66
           dd (13 << 16) | 16, (13 << 16) | 39
%endif
seed times PIXELS dw 0x1234
source_seed:
%ifdef NM_KEYCOPY16_SWAP_CAPTURE
    dw 0x0000, 0x003c, 0x5a00, 0x5a3c, 0x3c5a, 0x3c00, 0x005a, 0xffff
    dw 0x3c5a, 0x5a55, 0x773c, 0x0000, 0x3c55, 0x775a, 0x1357, 0xaaaa
%elifdef NM_KEYCOPY16_CAPTURE
    dw 0x0000, 0x003c, 0x5a00, 0x5a3c, 0x2468, 0x3c00, 0x005a, 0xffff
    dw 0x5a3c, 0x5a55, 0x773c, 0x0000, 0x00a5, 0xa500, 0x1357, 0xaaaa
%else
%assign i 0
%rep SOURCE_SIZE
%ifdef NM_WINBENCH_CAPTURE
%if i = 0 || i = 5
    db 0
%else
    db ((i * 73 + 19) ^ (i * 11)) & 0xff
%endif
%else
    db ((i * 73 + 19) ^ (i * 11)) & 0xff
%endif
%assign i i+1
%endrep
%endif
sparse_seed:
%assign i 0
%rep SPARSE_SIZE
    db ((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
%assign i i+1
%endrep
output:
    db CAPTURE_MAGIC
bar dd 0
initial_status dd 0xffffffff
baseline_status dd 0xffffffff
status_cases times CASES * 3 dd 0xffffffff
a20_verified db 0
a20_first db 0
a20_second db 0
saved db 0
baseline_ok db 0
transfer_started db 0
source_saved db 0
source_verified db 0
reboot_needed db 0
transfer_complete db 0
pixels_restored db 0
source_restored db 0
original times PIXELS dw 0
baseline times PIXELS dw 0
result_cases times CASES * PIXELS dw 0
xms_before dw 0xffff
xms_after dw 0xffff
source_original times SOURCE_SIZE db 0
source_after_cases times CASES * SOURCE_SIZE db 0
sparse_original times SPARSE_SIZE db 0
sparse_after_cases times CASES * SPARSE_SIZE db 0
%ifdef NM_FILL60_CAPTURE
alt_restored db 0
alt_original times ALT_PIXELS dw 0
alt_cases times CASES * ALT_PIXELS dw 0
%endif
%ifdef NM_FILLFLAGS_CAPTURE
pre_cases:
%rep CASES
    dd 0xffffffff, 0xffffffff, 0xffffffff
    dw 0xffff, 0xffff, 0xffff
%endrep
guard_changed db 0
%endif
output_end:
case_index db 0
command_offset dd 0
status_ptr dw 0
result_ptr dw 0
source_ptr dw 0
sparse_ptr dw 0
%ifdef NM_FILL60_CAPTURE
alt_ptr dw 0
alt_check times ALT_PIXELS dw 0
%endif
%ifdef NM_FILLFLAGS_CAPTURE
pre_ptr dw 0
%endif
restored times PIXELS dw 0
mode_info times 256 db 0
