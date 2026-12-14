/* Win98 DirectDraw probe: NMSEQ 8|6 tag [p] [s] [k] [t] [r] [w] [d] [2|3].
   p allocates video memory first; s shifts the overlay 16 pixels.
   k requests destination key 1; t also sets it on the primary surface.
   r reads the primary format and pixels, and captures unlocked graphics
   registers before show, during show and after hide.
   w tests three RGB565 swatches against one key; it requires 6, k, t and r.
   d temporarily writes overlay key registers; it requires w and key 0001h.
   2 and 3 select 16-bit keys 0020h and 0800h instead of 0001h.
   Build for Pentium MMX (e.g. -march=pentium-mmx), not the i686 default. */
#define WIN32_LEAN_AND_MEAN
#define DIRECTDRAW_VERSION 0x0300
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>

void *
memset(void *dst, int value, size_t count)
{
    unsigned char *p = dst;
    while (count--)
        *p++ = (unsigned char) value;
    return dst;
}

static HANDLE log_file;

static int
is_space(char ch)
{
    return ch == ' ' || ch == '\t';
}

static char
lower_ascii(char ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

static void
wait_with_messages(DWORD milliseconds)
{
    DWORD start = GetTickCount();
    MSG message;

    while ((DWORD) (GetTickCount() - start) < milliseconds) {
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
        Sleep(10);
    }
}

static void
usage(void)
{
    MessageBoxA(NULL, "Usage: NMSEQ 8|6 tag [p] [s] [k] [t] [r] [w] [d] [2|3]\n"
                "tag is one letter; t requires k; 2 and 3 require 6 and k.\n"
                "w requires 6, k, t and r; d requires w and key 1.",
                "NeoMagic overlay probe",
                MB_OK | MB_ICONERROR);
    ExitProcess(2);
}

static void
log_hex(const char *label, DWORD value)
{
    char line[80];
    static const char digits[] = "0123456789ABCDEF";
    unsigned i = 0, n;
    DWORD written;
    while (*label)
        line[i++] = *label++;
    for (n = 0; n < 8; n++)
        line[i++] = digits[(value >> (28 - n * 4)) & 15];
    line[i++] = '\r';
    line[i++] = '\n';
    if (!WriteFile(log_file, line, i, &written, NULL) || written != i ||
        !FlushFileBuffers(log_file)) {
        MessageBoxA(NULL, "Could not write or flush the results log.",
                    "NeoMagic overlay probe", MB_OK | MB_ICONERROR);
        ExitProcess(11);
    }
}

static unsigned char
port_read(unsigned short port)
{
    unsigned char value;
    __asm__ volatile ("inb %w1, %0" : "=a" (value) : "Nd" (port));
    return value;
}

static void
port_write(unsigned short port, unsigned char value)
{
    __asm__ volatile ("outb %0, %w1" : : "a" (value), "Nd" (port));
}

static int
read_key_registers(unsigned char key[3])
{
    static const unsigned char indices[] = { 0x09, 0x90, 0xb0, 0xc5, 0xc6, 0xc7 };
    unsigned char values[sizeof(indices)], saved = port_read(0x3ce);
    int valid = 1;
    unsigned i, pass;

    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < sizeof(indices); i++) {
            unsigned char value;
            port_write(0x3ce, indices[i]);
            if (port_read(0x3ce) != indices[i]) {
                valid = 0;
                break;
            }
            value = port_read(0x3cf);
            if (i == 0 && value != 0x26) {
                valid = 0;
                break;
            }
            if (pass == 0)
                values[i] = value;
            else if (values[i] != value)
                valid = 0;
        }
        if (!valid)
            break;
    }
    port_write(0x3ce, saved);
    if (port_read(0x3ce) != saved)
        valid = 0;
    if (valid && ((values[1] & 7) != 3 || (values[2] & 3) != 3))
        valid = 0;
    if (valid) {
        for (i = 0; i < 3; i++)
            key[i] = values[i + 3];
    }
    return valid;
}

static int
write_key_registers(const unsigned char key[3])
{
    unsigned char saved = port_read(0x3ce);
    int valid;
    unsigned i;

    port_write(0x3ce, 0x09);
    valid = port_read(0x3ce) == 0x09 && port_read(0x3cf) == 0x26;
    for (i = 0; valid && i < 3; i++) {
        port_write(0x3ce, 0xc5 + i);
        if (port_read(0x3ce) != 0xc5 + i) {
            valid = 0;
            break;
        }
        port_write(0x3cf, key[i]);
        if (port_read(0x3ce) != 0xc5 + i || port_read(0x3cf) != key[i])
            valid = 0;
    }
    port_write(0x3ce, saved);
    if (port_read(0x3ce) != saved)
        valid = 0;
    return valid;
}

static int
keys_equal(const unsigned char a[3], const unsigned char b[3])
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

static int
capture_registers(const char *stage)
{
    static const char digits[] = "0123456789ABCDEF";
    static const unsigned char indices[] = {
        0x90, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8,
        0xb9, 0xba, 0xbb, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7
    };
    unsigned char values[sizeof(indices)];
    unsigned char saved_index, lock, value;
    char label[] = "SHOW_GR00=";
    char valid_label[] = "SHOW_VALID=";
    int valid;
    unsigned i, pass;

    saved_index = port_read(0x3ce);
    port_write(0x3ce, 0x09);
    lock = port_read(0x3cf);
    valid = port_read(0x3ce) == 0x09 && lock == 0x26;
    if (valid) {
        for (pass = 0; pass < 2; pass++) {
            for (i = 0; i < sizeof(indices); i++) {
                port_write(0x3ce, indices[i]);
                value = port_read(0x3cf);
                if (port_read(0x3ce) != indices[i])
                    valid = 0;
                if (pass == 0)
                    values[i] = value;
                else if (values[i] != value)
                    valid = 0;
            }
        }
    }
    port_write(0x3ce, saved_index);
    if (port_read(0x3ce) != saved_index)
        valid = 0;

    for (i = 0; i < 4; i++) {
        label[i] = stage[i];
        valid_label[i] = stage[i];
    }
    log_hex(valid_label, valid);
    label[7] = '0';
    label[8] = '9';
    log_hex(label, lock);
    if (!valid)
        return 0;
    for (i = 0; i < sizeof(indices); i++) {
        label[7] = digits[indices[i] >> 4];
        label[8] = digits[indices[i] & 15];
        log_hex(label, values[i]);
    }
    return 1;
}

void WINAPI
start(void)
{
    static const unsigned char colors[6][3] = {
        {16, 128, 128}, {235, 128, 128}, {81, 90, 240},
        {145, 54, 34}, {41, 240, 110}, {128, 128, 128}
    };
    static const DWORD swatch_values[3] = { 0x0001, 0x0020, 0x0800 };
    static const char *swatch_fill_labels[3] = {
        "SWATCH_LEFT_FILL_HR=", "SWATCH_MIDDLE_FILL_HR=", "SWATCH_RIGHT_FILL_HR="
    };
    static const char *swatch_pixel_labels[3] = {
        "SWATCH_LEFT_PIXEL=", "SWATCH_MIDDLE_PIXEL=", "SWATCH_RIGHT_PIXEL="
    };
    const char *args = GetCommandLineA();
    int bits, padding = 0, keyed = 0, set_key = 0, capture = 0, capture_stages = 0, x, y;
    int swatches = 0, direct_key = 0, restore_failed = 0;
    DWORD key_value = 1;
    int alternate_key = 0;
    char name[] = "C:\\OVIS6.TXT";
    HWND window = NULL;
    WNDCLASSA window_class;
    IDirectDraw *dd = NULL;
    IDirectDrawSurface *primary = NULL, *overlay = NULL, *pad = NULL;
    DDSURFACEDESC desc;
    DDPIXELFORMAT primary_format;
    DDBLTFX fx;
    DDOVERLAYFX overlay_fx;
    RECT from = { 0, 0, 96, 64 }, to = { 80, 80, 176, 144 };
    RECT half = { 128, 80, 176, 144 };
    HRESULT hr = E_FAIL;

    if (*args == '"') {
        args++;
        while (*args && *args != '"')
            args++;
        if (*args != '"')
            usage();
        args++;
        if (*args && !is_space(*args))
            usage();
    } else {
        while (*args && !is_space(*args))
            args++;
    }
    while (is_space(*args))
        args++;
    if (*args != '8' && *args != '6')
        usage();
    bits = *args++ == '8' ? 8 : 16;
    while (is_space(*args))
        args++;
    if (lower_ascii(*args) < 'a' || lower_ascii(*args) > 'z')
        usage();
    name[6] = lower_ascii(*args++);
    while (*args) {
        char arg = lower_ascii(*args);
        if (arg == 's') {
            to.left += 16;
            to.right += 16;
            half.left += 16;
            half.right += 16;
        } else if (arg == 'p') {
            padding = 1;
        } else if (arg == 'k') {
            keyed = 1;
        } else if (arg == 't') {
            set_key = 1;
        } else if (arg == 'r') {
            capture = 1;
        } else if (arg == 'w') {
            swatches = 1;
        } else if (arg == 'd') {
            direct_key = 1;
        } else if (arg == '2' || arg == '3') {
            if (alternate_key)
                usage();
            alternate_key = 1;
            key_value = arg == '2' ? 0x0020 : 0x0800;
        } else if (!is_space(arg)) {
            usage();
        }
        args++;
    }
    if ((set_key && !keyed) || (alternate_key && (!keyed || bits != 16)) ||
        (swatches && (bits != 16 || !keyed || !set_key || !capture)) ||
        (direct_key && (!swatches || alternate_key)))
        usage();
    if (capture && !(GetVersion() & 0x80000000u)) {
        MessageBoxA(NULL, "Register capture requires Windows 9x on the NeoMagic test system.",
                    "NeoMagic overlay probe", MB_OK | MB_ICONERROR);
        ExitProcess(3);
    }
    name[7] = bits == 8 ? '8' : '6';
    log_file = CreateFileA(name, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (log_file == INVALID_HANDLE_VALUE) {
        char message[128];
        wsprintfA(message, "Cannot create %s (Windows error %lu).\n"
                  "Existing logs are not overwritten.", name, GetLastError());
        MessageBoxA(NULL, message, "NeoMagic overlay probe", MB_OK | MB_ICONERROR);
        ExitProcess(10);
    }
    log_hex("BITS=", bits);
    memset(&window_class, 0, sizeof(window_class));
    window_class.lpfnWndProc = DefWindowProcA;
    window_class.hInstance = GetModuleHandleA(NULL);
    window_class.lpszClassName = "NeoMagicOverlayProbe";
    if (!RegisterClassA(&window_class)) {
        log_hex("CLASS_ERROR=", GetLastError());
        goto done;
    }
    window = CreateWindowExA(0, window_class.lpszClassName, "Overlay test", WS_POPUP,
                             0, 0, 640, 480, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!window) {
        log_hex("WINDOW_ERROR=", GetLastError());
        goto done;
    }
    ShowWindow(window, SW_SHOW);
    hr = DirectDrawCreate(NULL, &dd, NULL);
    log_hex("CREATE_HR=", hr);
    if (FAILED(hr))
        goto done;
    hr = IDirectDraw_SetCooperativeLevel(dd, window, DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE);
    log_hex("COOP_HR=", hr);
    if (FAILED(hr))
        goto done;
    hr = IDirectDraw_SetDisplayMode(dd, 640, 480, bits);
    log_hex("MODE_HR=", hr);
    if (FAILED(hr))
        goto done;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw_CreateSurface(dd, &desc, &primary, NULL);
    log_hex("PRIMARY_HR=", hr);
    if (FAILED(hr))
        goto done;
    if (keyed) {
        DDCOLORKEY color_key = { key_value, key_value };
        log_hex("REQUESTED_KEY=", color_key.dwColorSpaceLowValue);
        if (set_key) {
            hr = IDirectDrawSurface_SetColorKey(primary, DDCKEY_DESTOVERLAY, &color_key);
            log_hex("SETKEY_HR=", hr);
            if (FAILED(hr))
                goto done;
        }
    }
    memset(&fx, 0, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = keyed ? key_value : (bits == 8 ? 0x12 : 0x001f);
    hr = IDirectDrawSurface_Blt(primary, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    log_hex("BACKGROUND_HR=", hr);
    if (FAILED(hr))
        goto done;
    fx.dwFillColor = bits == 8 ? 0x14 : 0xf800;
    hr = IDirectDrawSurface_Blt(primary, &half, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    log_hex("SECOND_BACKGROUND_HR=", hr);
    if (FAILED(hr))
        goto done;
    if (swatches) {
        RECT area = { to.left - 2, to.top - 2, to.right + 2, to.bottom + 2 };

        fx.dwFillColor = 0xf800;
        hr = IDirectDrawSurface_Blt(primary, &area, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
        log_hex("SWATCH_FRAME_HR=", hr);
        if (FAILED(hr))
            goto done;
        for (x = 0; x < 3; x++) {
            area.left = to.left + x * 32;
            area.right = area.left + 32;
            area.top = to.top;
            area.bottom = to.bottom;
            fx.dwFillColor = swatch_values[x];
            hr = IDirectDrawSurface_Blt(primary, &area, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
            log_hex(swatch_fill_labels[x], hr);
            if (FAILED(hr))
                goto done;
        }
    }
    if (capture) {
        unsigned char *key_pixel, *other_pixel;
        DWORD key_pixel_value, other_pixel_value;
        DWORD swatch_pixels[3];

        memset(&primary_format, 0, sizeof(primary_format));
        primary_format.dwSize = sizeof(primary_format);
        hr = IDirectDrawSurface_GetPixelFormat(primary, &primary_format);
        log_hex("PRIMARY_FORMAT_HR=", hr);
        if (FAILED(hr))
            goto done;
        log_hex("PRIMARY_FORMAT_FLAGS=", primary_format.dwFlags);
        log_hex("PRIMARY_FORMAT_BITS=", primary_format.dwRGBBitCount);
        log_hex("PRIMARY_FORMAT_R=", primary_format.dwRBitMask);
        log_hex("PRIMARY_FORMAT_G=", primary_format.dwGBitMask);
        log_hex("PRIMARY_FORMAT_B=", primary_format.dwBBitMask);
        if (direct_key && (!(primary_format.dwFlags & DDPF_RGB) ||
                           primary_format.dwRGBBitCount != 16 ||
                           primary_format.dwRBitMask != 0xf800 ||
                           primary_format.dwGBitMask != 0x07e0 ||
                           primary_format.dwBBitMask != 0x001f)) {
            log_hex("DIRECT_FORMAT_ERROR=", 1);
            hr = E_FAIL;
            goto done;
        }

        memset(&desc, 0, sizeof(desc));
        desc.dwSize = sizeof(desc);
        hr = IDirectDrawSurface_Lock(primary, NULL, &desc, DDLOCK_READONLY | DDLOCK_WAIT, NULL);
        if (FAILED(hr)) {
            log_hex("PRIMARY_LOCK_HR=", hr);
            goto done;
        }
        if (!desc.lpSurface || desc.lPitch < 640 * (bits / 8)) {
            hr = IDirectDrawSurface_Unlock(primary, desc.lpSurface);
            log_hex("PRIMARY_LOCK_HR=", DD_OK);
            log_hex("PRIMARY_LAYOUT_ERROR=", 1);
            log_hex("PRIMARY_UNLOCK_HR=", hr);
            if (SUCCEEDED(hr))
                hr = E_FAIL;
            goto done;
        }
        key_pixel = (unsigned char *) desc.lpSurface + to.top * desc.lPitch + to.left * (bits / 8);
        other_pixel = (unsigned char *) desc.lpSurface + half.top * desc.lPitch + half.left * (bits / 8);
        key_pixel_value = key_pixel[0] | (bits == 16 ? key_pixel[1] << 8 : 0);
        other_pixel_value = other_pixel[0] | (bits == 16 ? other_pixel[1] << 8 : 0);
        if (swatches) {
            for (x = 0; x < 3; x++) {
                unsigned char *p = (unsigned char *) desc.lpSurface +
                                   (to.top + 32) * desc.lPitch + (to.left + x * 32 + 16) * 2;
                swatch_pixels[x] = p[0] | (p[1] << 8);
            }
        }
        hr = IDirectDrawSurface_Unlock(primary, desc.lpSurface);
        log_hex("PRIMARY_LOCK_HR=", DD_OK);
        if (swatches) {
            for (x = 0; x < 3; x++)
                log_hex(swatch_pixel_labels[x], swatch_pixels[x]);
        } else {
            log_hex("PRIMARY_KEY_PIXEL=", key_pixel_value);
            log_hex("PRIMARY_OTHER_PIXEL=", other_pixel_value);
        }
        log_hex("PRIMARY_UNLOCK_HR=", hr);
        if (FAILED(hr))
            goto done;
        if (direct_key && (swatch_pixels[0] != swatch_values[0] ||
                           swatch_pixels[1] != swatch_values[1] ||
                           swatch_pixels[2] != swatch_values[2])) {
            log_hex("DIRECT_SWATCH_ERROR=", 1);
            hr = E_FAIL;
            goto done;
        }
    }
    if (padding) {
        memset(&desc, 0, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
        desc.dwWidth = 256;
        desc.dwHeight = 64;
        hr = IDirectDraw_CreateSurface(dd, &desc, &pad, NULL);
        log_hex("PAD_HR=", hr);
        if (FAILED(hr))
            goto done;
    }
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_OVERLAY | DDSCAPS_VIDEOMEMORY;
    desc.dwWidth = 96;
    desc.dwHeight = 64;
    desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
    desc.ddpfPixelFormat.dwFlags = DDPF_FOURCC;
    desc.ddpfPixelFormat.dwFourCC = 0x32595559;
    hr = IDirectDraw_CreateSurface(dd, &desc, &overlay, NULL);
    log_hex("OVERLAY_HR=", hr);
    if (FAILED(hr))
        goto done;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(overlay, NULL, &desc, DDLOCK_WAIT, NULL);
    log_hex("LOCK_HR=", hr);
    if (FAILED(hr))
        goto done;
    log_hex("OVERLAY_PITCH=", desc.lPitch);
    log_hex("OVERLAY_FOURCC=", desc.ddpfPixelFormat.dwFourCC);
    log_hex("OVERLAY_POINTER=", (DWORD) desc.lpSurface);
    for (y = 0; y < 64; y++)
        for (x = 0; x < 96; x += 2) {
            unsigned char *p = (unsigned char *) desc.lpSurface + y * desc.lPitch + x * 2;
            const unsigned char *color = colors[swatches ? 1 : x / 16];
            p[0] = p[2] = color[0];
            p[1] = color[1];
            p[3] = color[2];
        }
    hr = IDirectDrawSurface_Unlock(overlay, desc.lpSurface);
    log_hex("UNLOCK_HR=", hr);
    if (FAILED(hr))
        goto done;
    memset(&overlay_fx, 0, sizeof(overlay_fx));
    overlay_fx.dwSize = sizeof(overlay_fx);
    overlay_fx.dckDestColorkey.dwColorSpaceLowValue = key_value;
    overlay_fx.dckDestColorkey.dwColorSpaceHighValue = key_value;
    if (capture && capture_registers("BEFO"))
        capture_stages |= 1;
    hr = IDirectDrawSurface_UpdateOverlay(overlay, &from, primary, &to,
                                         DDOVER_SHOW | (keyed ? DDOVER_KEYDESTOVERRIDE : 0),
                                         keyed ? &overlay_fx : NULL);
    log_hex("SHOW_HR=", hr);
    if (FAILED(hr))
        goto done;
    if (capture && capture_registers("SHOW"))
        capture_stages |= 2;
    wait_with_messages(20000);
    if (direct_key) {
        static const unsigned char test_keys[2][3] = { { 1, 0, 0 }, { 0, 0, 1 } };
        static const char *phase_fill_labels[2] = { "DIRECT_A_MARKER_HR=", "DIRECT_B_MARKER_HR=" };
        static const char *phase_valid_labels[2] = { "DIRECT_A_VALID=", "DIRECT_B_VALID=" };
        static const char *phase_restore_labels[2] = { "DIRECT_A_RESTORED=", "DIRECT_B_RESTORED=" };
        const DWORD marker_colors[2] = { 0x07e0, 0x001f };
        RECT marker = { to.left, to.bottom + 4, to.right, to.bottom + 12 };
        unsigned char original[3], start_key[3], end_key[3], restored_key[3];
        int phase_valid, restored;

        if ((capture_stages & 3) != 3 || !read_key_registers(original)) {
            log_hex("DIRECT_PREFLIGHT_ERROR=", 1);
            hr = E_FAIL;
            goto done;
        }
        log_hex("DIRECT_ORIGINAL_C5=", original[0]);
        log_hex("DIRECT_ORIGINAL_C6=", original[1]);
        log_hex("DIRECT_ORIGINAL_C7=", original[2]);
        for (x = 0; x < 2; x++) {
            fx.dwFillColor = marker_colors[x];
            hr = IDirectDrawSurface_Blt(primary, &marker, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
            log_hex(phase_fill_labels[x], hr);
            if (FAILED(hr))
                goto done;
            phase_valid = write_key_registers(test_keys[x]);
            if (phase_valid)
                phase_valid = read_key_registers(start_key) && keys_equal(start_key, test_keys[x]);
            if (phase_valid) {
                wait_with_messages(12000);
                phase_valid = read_key_registers(end_key) && keys_equal(end_key, test_keys[x]);
            }
            restored = write_key_registers(original);
            if (restored)
                restored = read_key_registers(restored_key) && keys_equal(restored_key, original);
            if (!restored) {
                restore_failed = 1;
                hr = E_FAIL;
                goto done;
            }
            log_hex(phase_valid_labels[x], phase_valid);
            log_hex(phase_restore_labels[x], restored);
            if (!phase_valid) {
                hr = E_FAIL;
                goto done;
            }
        }
    }
    hr = IDirectDrawSurface_UpdateOverlay(overlay, NULL, primary, NULL, DDOVER_HIDE, NULL);
    log_hex("HIDE_HR=", hr);
    if (FAILED(hr))
        goto done;
    if (capture && capture_registers("HIDE"))
        capture_stages |= 4;
    wait_with_messages(5000);
done:
    if (overlay)
        IDirectDrawSurface_Release(overlay);
    if (pad)
        IDirectDrawSurface_Release(pad);
    if (primary)
        IDirectDrawSurface_Release(primary);
    if (dd) {
        IDirectDraw_RestoreDisplayMode(dd);
        IDirectDraw_SetCooperativeLevel(dd, window, DDSCL_NORMAL);
        IDirectDraw_Release(dd);
    }
    if (window)
        DestroyWindow(window);
    if (restore_failed) {
        MessageBoxA(NULL, "Could not verify restoration of the overlay key registers.\n"
                    "If the display is abnormal, restart Windows.",
                    "NeoMagic overlay probe", MB_OK | MB_ICONERROR);
        log_hex("DIRECT_RESTORE_ERROR=", 1);
    }
    log_hex("RESULT=", hr);
    if (capture) {
        log_hex("CAPTURE_STAGES=", capture_stages);
        log_hex("CAPTURE_RESULT=", capture_stages == 7 ? 0 : 1);
    }
    CloseHandle(log_file);
    if (!restore_failed && FAILED(hr)) {
        char message[128];
        wsprintfA(message, "Probe failed: %08lX.\nSee %s for details.", (DWORD) hr, name);
        MessageBoxA(NULL, message, "NeoMagic overlay probe", MB_OK | MB_ICONERROR);
    } else if (!restore_failed && capture && capture_stages != 7) {
        MessageBoxA(NULL, "Register capture was incomplete or unstable; see the log.",
                    "NeoMagic overlay probe", MB_OK | MB_ICONERROR);
    }
    ExitProcess(FAILED(hr) ? 1 : capture && capture_stages != 7 ? 3 : 0);
}
