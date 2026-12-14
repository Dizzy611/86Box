/* Win98 DirectDraw system-to-video upload comparison. */
#define WIN32_LEAN_AND_MEAN
#define DIRECTDRAW_VERSION 0x0300
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>

#define WIDTH 360
#define HEIGHT 28

static HANDLE log_file;
static int log_failed;
static DDPIXELFORMAT display_format;
static unsigned short expected[WIDTH * HEIGHT];

void *
memset(void *dst, int value, size_t count)
{
    unsigned char *p = dst;
    while (count--)
        *p++ = (unsigned char) value;
    return dst;
}

static void
log_text(const char *text)
{
    DWORD length = 0, written = 0;
    while (text[length])
        length++;
    if (!WriteFile(log_file, text, length, &written, NULL) || written != length ||
        !FlushFileBuffers(log_file))
        log_failed = 1;
}

static void
log_hex(const char *label, DWORD value)
{
    char line[80];
    static const char digits[] = "0123456789ABCDEF";
    unsigned int i = 0, n;
    while (*label)
        line[i++] = *label++;
    for (n = 0; n < 8; n++)
        line[i++] = digits[(value >> (28 - n * 4)) & 15];
    line[i++] = '\r';
    line[i++] = '\n';
    line[i] = 0;
    log_text(line);
}

static unsigned short
pattern(int x, int y, int seed)
{
    return (unsigned short) ((x * 109 + y * 397 + seed * 1777) ^
                             (x * 31 + y * 71 + seed * 313));
}

static HRESULT
lock_surface(IDirectDrawSurface *surface, DDSURFACEDESC *desc)
{
    memset(desc, 0, sizeof(*desc));
    desc->dwSize = sizeof(*desc);
    return IDirectDrawSurface_Lock(surface, NULL, desc, DDLOCK_WAIT, NULL);
}

static HRESULT
initialize(IDirectDrawSurface *surface, int seed, int save_expected)
{
    DDSURFACEDESC desc;
    HRESULT hr = lock_surface(surface, &desc);
    int x, y;
    if (FAILED(hr))
        return hr;
    for (y = 0; y < HEIGHT; y++)
        for (x = 0; x < WIDTH; x++) {
            unsigned short value = pattern(x, y, seed);
            unsigned char *p = (unsigned char *) desc.lpSurface + y * desc.lPitch + x * 2;
            p[0] = (unsigned char) value;
            p[1] = (unsigned char) (value >> 8);
            if (save_expected)
                expected[y * WIDTH + x] = value;
        }
    return IDirectDrawSurface_Unlock(surface, desc.lpSurface);
}

static HRESULT
verify(IDirectDrawSurface *surface, int source, DWORD *mismatches)
{
    DDSURFACEDESC desc;
    HRESULT hr = lock_surface(surface, &desc);
    int x, y;
    if (FAILED(hr))
        return hr;
    *mismatches = 0;
    for (y = 0; y < HEIGHT; y++)
        for (x = 0; x < WIDTH; x++) {
            const unsigned char *p = (const unsigned char *) desc.lpSurface + y * desc.lPitch + x * 2;
            unsigned short value = (unsigned short) (p[0] | (p[1] << 8));
            unsigned short wanted = source ? pattern(x, y, 2) : expected[y * WIDTH + x];
            if (value != wanted)
                ++*mismatches;
        }
    return IDirectDrawSurface_Unlock(surface, desc.lpSurface);
}

static HRESULT
create_surface(IDirectDraw *dd, DWORD memory, IDirectDrawSurface **surface)
{
    DDSURFACEDESC desc;
    HRESULT hr;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = WIDTH;
    desc.dwHeight = HEIGHT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | memory;
    hr = IDirectDraw_CreateSurface(dd, &desc, surface, NULL);
    if (FAILED(hr))
        return hr;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_GetSurfaceDesc(*surface, &desc);
    if (FAILED(hr))
        return hr;
    log_hex(memory == DDSCAPS_VIDEOMEMORY ? "DST_CAPS=" : "SRC_CAPS=", desc.ddsCaps.dwCaps);
    log_hex(memory == DDSCAPS_VIDEOMEMORY ? "DST_PITCH=" : "SRC_PITCH=", desc.lPitch);
    log_hex(memory == DDSCAPS_VIDEOMEMORY ? "DST_BPP=" : "SRC_BPP=", desc.ddpfPixelFormat.dwRGBBitCount);
    log_hex(memory == DDSCAPS_VIDEOMEMORY ? "DST_R=" : "SRC_R=", desc.ddpfPixelFormat.dwRBitMask);
    log_hex(memory == DDSCAPS_VIDEOMEMORY ? "DST_G=" : "SRC_G=", desc.ddpfPixelFormat.dwGBitMask);
    log_hex(memory == DDSCAPS_VIDEOMEMORY ? "DST_B=" : "SRC_B=", desc.ddpfPixelFormat.dwBBitMask);
    if (!(desc.ddsCaps.dwCaps & memory) || desc.ddpfPixelFormat.dwRGBBitCount != 16 ||
        !(desc.ddpfPixelFormat.dwFlags & DDPF_RGB) ||
        desc.ddpfPixelFormat.dwRBitMask != display_format.dwRBitMask ||
        desc.ddpfPixelFormat.dwGBitMask != display_format.dwGBitMask ||
        desc.ddpfPixelFormat.dwBBitMask != display_format.dwBBitMask ||
        desc.dwWidth != WIDTH || desc.dwHeight != HEIGHT || desc.lPitch < WIDTH * 2)
        return E_FAIL;
    return DD_OK;
}

void WINAPI
start(void)
{
    static const int widths[] = { 346, 347 };
    IDirectDraw *dd = NULL;
    IDirectDrawSurface *src = NULL, *dst = NULL;
    DDSURFACEDESC mode;
    HRESULT hr = E_FAIL;
    DWORD mismatches;
    unsigned int c;
    int x, y, failures = 0;

    log_file = CreateFileA("C:\\NMODD16.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (log_file == INVALID_HANDLE_VALUE) {
        MessageBoxA(NULL, "Could not create C:\\NMODD16.TXT; no test was run.",
                    "NeoMagic upload test", MB_OK | MB_ICONERROR);
        ExitProcess(10);
    }
    hr = DirectDrawCreate(NULL, &dd, NULL);
    log_hex("CREATE_HR=", hr);
    if (FAILED(hr))
        goto done;
    hr = IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
    log_hex("COOP_HR=", hr);
    if (FAILED(hr))
        goto done;
    memset(&mode, 0, sizeof(mode));
    mode.dwSize = sizeof(mode);
    hr = IDirectDraw_GetDisplayMode(dd, &mode);
    log_hex("DISPLAY_HR=", hr);
    if (FAILED(hr))
        goto done;
    log_hex("DISPLAY_BPP=", mode.ddpfPixelFormat.dwRGBBitCount);
    log_hex("DISPLAY_R=", mode.ddpfPixelFormat.dwRBitMask);
    log_hex("DISPLAY_G=", mode.ddpfPixelFormat.dwGBitMask);
    log_hex("DISPLAY_B=", mode.ddpfPixelFormat.dwBBitMask);
    if (mode.ddpfPixelFormat.dwRGBBitCount != 16 ||
        !(mode.ddpfPixelFormat.dwFlags & DDPF_RGB)) {
        hr = E_FAIL;
        goto done;
    }
    display_format = mode.ddpfPixelFormat;
    hr = create_surface(dd, DDSCAPS_VIDEOMEMORY, &dst);
    log_hex("DST_HR=", hr);
    if (FAILED(hr))
        goto done;
    hr = create_surface(dd, DDSCAPS_SYSTEMMEMORY, &src);
    log_hex("SRC_HR=", hr);
    if (FAILED(hr))
        goto done;
    for (c = 0; c < sizeof(widths) / sizeof(widths[0]); c++) {
        RECT from = { 3, 2, 3 + widths[c], 22 };
        RECT to = { 5, 4, 5 + widths[c], 24 };
        log_hex("CASE_WIDTH=", widths[c]);
        hr = initialize(src, 2, 0);
        log_hex("INIT_SRC_HR=", hr);
        if (FAILED(hr) || log_failed)
            goto done;
        hr = initialize(dst, 1, 1);
        log_hex("INIT_DST_HR=", hr);
        if (FAILED(hr) || log_failed)
            goto done;
        hr = verify(src, 1, &mismatches);
        log_hex("INITIAL_SRC_HR=", hr);
        if (FAILED(hr) || log_failed)
            goto done;
        log_hex("INITIAL_SRC_MISMATCHES=", mismatches);
        if (mismatches || log_failed) {
            hr = E_FAIL;
            goto done;
        }
        hr = verify(dst, 0, &mismatches);
        log_hex("INITIAL_DST_HR=", hr);
        if (FAILED(hr) || log_failed)
            goto done;
        log_hex("INITIAL_DST_MISMATCHES=", mismatches);
        if (mismatches || log_failed) {
            hr = E_FAIL;
            goto done;
        }
        log_text("BEGIN_BLT\r\n");
        if (log_failed)
            goto done;
        hr = IDirectDrawSurface_Blt(dst, &to, src, &from, DDBLT_WAIT, NULL);
        log_hex("BLT_HR=", hr);
        if (FAILED(hr))
            goto done;
        for (y = 0; y < 20; y++)
            for (x = 0; x < widths[c]; x++)
                expected[(y + 4) * WIDTH + x + 5] = pattern(x + 3, y + 2, 2);
        log_text("BEGIN_VERIFY_DST\r\n");
        if (log_failed)
            goto done;
        hr = verify(dst, 0, &mismatches);
        log_hex("VERIFY_DST_HR=", hr);
        if (FAILED(hr))
            goto done;
        log_hex("DST_MISMATCHES=", mismatches);
        failures |= mismatches != 0;
        log_text("BEGIN_VERIFY_SRC\r\n");
        if (log_failed)
            goto done;
        hr = verify(src, 1, &mismatches);
        log_hex("VERIFY_SRC_HR=", hr);
        if (FAILED(hr))
            goto done;
        log_hex("SRC_MISMATCHES=", mismatches);
        failures |= mismatches != 0;
    }
    hr = failures || log_failed ? E_FAIL : DD_OK;

done:
    if (log_failed)
        hr = E_FAIL;
    log_hex("RESULT=", hr);
    if (src)
        IDirectDrawSurface_Release(src);
    if (dst)
        IDirectDrawSurface_Release(dst);
    if (dd)
        IDirectDraw_Release(dd);
    if (!CloseHandle(log_file) || log_failed) {
        MessageBoxA(NULL, "The upload test could not write its complete log.",
                    "NeoMagic upload test", MB_OK | MB_ICONERROR);
        ExitProcess(11);
    }
    ExitProcess(FAILED(hr) ? 1 : 0);
}
