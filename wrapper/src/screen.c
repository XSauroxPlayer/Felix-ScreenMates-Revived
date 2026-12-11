/* How the mate reaches the screen.

   The original: each visible piece of the mate is a rectangular popup window of class "CHsmate". Before painting,
   the game moves the window away, has every other window repaint (EnumWindows + UpdateWindow, 0x40b1d0), copies
   the screen under the window into a "background" bitmap (BitBlt from GetDC(NULL)), moves the window back and paints
   the sprites over that background (0x40b3e0). With DWM the copy is taken from a desktop that has not been composed
   yet, and it goes stale as soon as anything under the mate changes: boxes of old screen around the mate, trails.

   Here:
   - "CHsmate" windows are layered (WS_EX_LAYERED). Every copy from the screen yields the key colour instead, so the
     game composes its sprites over the key colour; its WM_PAINT draws into a bitmap of ours, which becomes the
     window's content through UpdateLayeredWindow with the key colour fully transparent.
   - The game sees a screen smaller by the scale factor (Scale in FelixScreenMates.ini): the screen size, the work
     area, window rectangles, the cursor and mouse messages are divided, its window positions and the popup menu
     position are multiplied, and the mate's pictures are enlarged when they are presented.
   - The process is per-monitor DPI aware, so the scale is ours alone (no blurry DWM stretching).
   - Windows that DWM cloaks (suspended store apps, windows on other virtual desktops) are invisible to the game, and
     other programs' windows are measured by their visible frame, without the invisible resize borders, so the mate
     stands on title bars that are really there.
   - The hidden "trail" window (shown under the mate for an instant to make the windows below repaint) stays hidden.
   - Dialogs: the goodbye picture shown on Exit (dialog 0x6b: the game sizes it to its picture and paints the picture
     in WM_PAINT) is painted into a logical bitmap and enlarged like the mate, with its mouse positions divided. The
     other dialogs (About) are centred on the screen instead of at the hidden owner's corner, and close with Esc or
     their X button (the About dialog only knew its Close button). */
#include "common.h"
#include <dwmapi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KEY_RGB RGB(255, 0, 254)        /* not in the game's palette (IDB_PAL): never part of a sprite */
#define KEY_BGRX 0x00ff00feu            /* the same colour as a 32-bit DIB pixel */
#define MAX_MATES 64
#define MAX_SCREEN_DCS 16
#define FELIX_REPAINT_ENUM_PROC 0x40b1d0 /* the EnumWindows callback that calls UpdateWindow on every window */
#define DLG_PICTURE 0x6b                /* the goodbye picture, proc 0x403a90 */
#define PROP_PROC "FelixRevivedProc"
#define PROP_PICTURE "FelixRevivedPicture"

typedef struct {
    HWND hwnd;
    RECT rc;                            /* the game's (logical) window rectangle */
    BOOL moved;                         /* rc changed since the window was last placed on the screen */
    BOOL presented;                     /* UpdateLayeredWindow has given it content */
    BOOL dirty;                         /* invalidated: layered windows get no WM_PAINT, we send it */
    PAINTSTRUCT ps;                     /* the real BeginPaint, until EndPaint */
    HDC dc;                             /* what the game paints into: logical size */
    HBITMAP dib;
    HGDIOBJ dib_old;
    DWORD *bits;
    int w, h;
    HDC pdc;                            /* the presented picture: physical size, premultiplied alpha */
    HBITMAP pdib;
    HGDIOBJ pdib_old;
    DWORD *pbits;
    int pw, ph;
} Mate;

static Mate g_mates[MAX_MATES];

/* the goodbye picture dialog's paint bitmap (logical size) */
static struct {
    HWND hwnd;
    PAINTSTRUCT ps;
    HDC dc;
    HBITMAP dib;
    HGDIOBJ dib_old;
    DWORD *bits;
    int w, h;
} g_pic;
static DLGPROC g_pending_dlgproc;
static BOOL g_pending_picture;
static HDC g_screen_dcs[MAX_SCREEN_DCS];
static double g_scale = 1.0;
static BOOL g_smooth;
static HBRUSH g_key_brush;
static DWORD g_pid;
static BOOL g_creating;                 /* inside CreateWindowEx of a "CHsmate" window */
static RECT g_create_rc;
static WNDPROC g_mate_proc, g_trail_proc;
static DWORD g_shots_every, g_shots_last, g_shots_max = 200;
static int g_shots_n;

static HWND (WINAPI *real_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static ATOM (WINAPI *real_RegisterClassA)(const WNDCLASSA *);
static BOOL (WINAPI *real_GetWindowRect)(HWND, LPRECT);
static BOOL (WINAPI *real_GetClientRect)(HWND, LPRECT);
static BOOL (WINAPI *real_MoveWindow)(HWND, int, int, int, int, BOOL);
static BOOL (WINAPI *real_SetWindowPos)(HWND, HWND, int, int, int, int, UINT);
static HDC (WINAPI *real_BeginPaint)(HWND, LPPAINTSTRUCT);
static BOOL (WINAPI *real_EndPaint)(HWND, const PAINTSTRUCT *);
static HDC (WINAPI *real_GetDC)(HWND);
static int (WINAPI *real_ReleaseDC)(HWND, HDC);
static BOOL (WINAPI *real_BitBlt)(HDC, int, int, int, int, HDC, int, int, DWORD);
static BOOL (WINAPI *real_EnumWindows)(WNDENUMPROC, LPARAM);
static BOOL (WINAPI *real_IsWindowVisible)(HWND);
static BOOL (WINAPI *real_GetCursorPos)(LPPOINT);
static int (WINAPI *real_GetDeviceCaps)(HDC, int);
static BOOL (WINAPI *real_SystemParametersInfoA)(UINT, UINT, PVOID, UINT);
static BOOL (WINAPI *real_TrackPopupMenu)(HMENU, UINT, int, int, int, HWND, const RECT *);
static BOOL (WINAPI *real_InvalidateRect)(HWND, const RECT *, BOOL);
static BOOL (WINAPI *real_GetUpdateRect)(HWND, LPRECT, BOOL);
static BOOL (WINAPI *real_UpdateWindow)(HWND);
static INT_PTR (WINAPI *real_DialogBoxParamA)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);

/* ---- coordinates: logical (what the game sees) <-> physical (the screen) ---- */

static int to_phys(int v) { return (int)floor(v * g_scale + 0.5); }
static int to_log(int v) { return (int)floor(v / g_scale + 0.5); }

static void rect_to_log(RECT *r)
{
    SetRect(r, to_log(r->left), to_log(r->top), to_log(r->right), to_log(r->bottom));
}

static BOOL has_class(HWND hwnd, const char *name)
{
    char cls[64];
    return hwnd && GetClassNameA(hwnd, cls, sizeof cls) && !lstrcmpiA(cls, name);
}

static BOOL is_foreign(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid != g_pid;
}

/* ---- the mate's windows ---- */

static Mate *find_mate(HWND hwnd)
{
    if (!hwnd) return NULL;
    for (int i = 0; i < MAX_MATES; i++)
        if (g_mates[i].hwnd == hwnd) return &g_mates[i];
    return NULL;
}

/* the entry of a "CHsmate" window, made on first use (its WM_CREATE already asks for its rectangle) */
static Mate *mate_of(HWND hwnd)
{
    Mate *m = find_mate(hwnd);
    if (m || !has_class(hwnd, "CHsmate")) return m;
    for (int i = 0; i < MAX_MATES; i++) {
        if (g_mates[i].hwnd) continue;
        m = &g_mates[i];
        memset(m, 0, sizeof *m);
        m->hwnd = hwnd;
        if (g_creating) {
            m->rc = g_create_rc;
        } else {
            real_GetWindowRect(hwnd, &m->rc);
            rect_to_log(&m->rc);
        }
        log_debug("mate window %p at %ld,%ld %ldx%ld", (void *)hwnd, m->rc.left, m->rc.top,
                  m->rc.right - m->rc.left, m->rc.bottom - m->rc.top);
        return m;
    }
    log_line("more than %d mate windows: %p not handled", MAX_MATES, (void *)hwnd);
    return NULL;
}

static void free_dib(HDC *dc, HBITMAP *bmp, HGDIOBJ *old)
{
    if (*dc) {
        SelectObject(*dc, *old);
        DeleteDC(*dc);
    }
    if (*bmp) DeleteObject(*bmp);
    *dc = NULL;
    *bmp = NULL;
}

static void mate_free(Mate *m)
{
    free_dib(&m->dc, &m->dib, &m->dib_old);
    free_dib(&m->pdc, &m->pdib, &m->pdib_old);
    memset(m, 0, sizeof *m);
}

/* a top-down 32-bit DIB selected into a new memory DC */
static BOOL make_dib(int w, int h, HDC *dc, HBITMAP *bmp, HGDIOBJ *old, DWORD **bits)
{
    free_dib(dc, bmp, old);
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB } };
    *dc = CreateCompatibleDC(NULL);
    *bmp = CreateDIBSection(*dc, &bi, DIB_RGB_COLORS, (void **)bits, NULL, 0);
    if (!*dc || !*bmp) {
        log_line("CreateDIBSection %dx%d failed", w, h);
        free_dib(dc, bmp, old);
        return FALSE;
    }
    *old = SelectObject(*dc, *bmp);
    return TRUE;
}

/* the paint bitmap at the window's logical size, key colour where the game paints nothing */
static BOOL mate_paint_target(Mate *m)
{
    int w = m->rc.right - m->rc.left, h = m->rc.bottom - m->rc.top;
    if (w <= 0 || h <= 0) return FALSE;
    if (!m->dc || w != m->w || h != m->h) {
        if (!make_dib(w, h, &m->dc, &m->dib, &m->dib_old, &m->bits)) return FALSE;
        m->w = w;
        m->h = h;
        for (int i = 0; i < w * h; i++) m->bits[i] = KEY_BGRX;
    }
    return TRUE;
}

static inline DWORD premul(DWORD px)
{
    return (px & 0xffffff) == KEY_BGRX ? 0 : (px | 0xff000000u);
}

/* logical picture -> physical picture with alpha: nearest neighbour, or bilinear on premultiplied pixels */
static void scale_picture(const Mate *m)
{
    const DWORD *src = m->bits;
    int w = m->w, h = m->h, pw = m->pw, ph = m->ph;
    if (!g_smooth || (pw == w && ph == h)) {
        int *xs = (int *)malloc(sizeof(int) * pw);
        for (int x = 0; x < pw; x++) xs[x] = (int)((long long)x * w / pw);
        for (int y = 0; y < ph; y++) {
            const DWORD *row = src + (size_t)((long long)y * h / ph) * w;
            DWORD *out = m->pbits + (size_t)y * pw;
            for (int x = 0; x < pw; x++) out[x] = premul(row[xs[x]]);
        }
        free(xs);
        return;
    }
    for (int y = 0; y < ph; y++) {
        double fy = (y + 0.5) * h / ph - 0.5;
        int y0 = (int)floor(fy), ty = (int)((fy - y0) * 256);
        int y1 = y0 + 1;
        if (y0 < 0) y0 = 0;
        if (y1 > h - 1) y1 = h - 1;
        if (y0 > h - 1) y0 = h - 1;
        DWORD *out = m->pbits + (size_t)y * pw;
        for (int x = 0; x < pw; x++) {
            double fx = (x + 0.5) * w / pw - 0.5;
            int x0 = (int)floor(fx), tx = (int)((fx - x0) * 256);
            int x1 = x0 + 1;
            if (x0 < 0) x0 = 0;
            if (x1 > w - 1) x1 = w - 1;
            if (x0 > w - 1) x0 = w - 1;
            DWORD p[4] = { premul(src[y0 * w + x0]), premul(src[y0 * w + x1]),
                           premul(src[y1 * w + x0]), premul(src[y1 * w + x1]) };
            int wt[4] = { (256 - tx) * (256 - ty), tx * (256 - ty), (256 - tx) * ty, tx * ty };
            DWORD r = 0;
            for (int s = 0; s < 32; s += 8) {
                unsigned v = 0;
                for (int k = 0; k < 4; k++) v += ((p[k] >> s) & 0xff) * wt[k];
                r |= ((v + 32768) >> 16) << s;
            }
            out[x] = r;
        }
    }
}

static void write_bmp(const char *path, const DWORD *px, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    BITMAPINFOHEADER bh = { sizeof bh, w, -h, 1, 32, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, (DWORD)(sizeof fh + sizeof bh + (size_t)w * h * 4), 0, 0, sizeof fh + sizeof bh };
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bh, sizeof bh, 1, f);
    fwrite(px, 4, (size_t)w * h, f);
    fclose(f);
}

/* Test aid (FELIX_SHOTS=<ms>): the logical screen with every mate window on a grey checkerboard, so the frames
   show what the user would see even on the hidden test desktop; and the physical picture of the window just
   presented, its transparent parts as checkerboard. Files go to shots\ in the game folder. */
static void dump_frame(const Mate *cur)
{
    DWORD now = GetTickCount();
    if (!g_shots_every || g_shots_n >= (int)g_shots_max || now - g_shots_last < g_shots_every) return;
    g_shots_last = now;
    int sw = to_log(GetSystemMetrics(SM_CXSCREEN)), sh = to_log(GetSystemMetrics(SM_CYSCREEN));
    DWORD *img = (DWORD *)malloc((size_t)sw * sh * 4);
    if (!img) return;
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < sw; x++) img[y * sw + x] = ((x >> 4) + (y >> 4)) & 1 ? 0x909090 : 0xb0b0b0;
    for (int i = 0; i < MAX_MATES; i++) {
        const Mate *m = &g_mates[i];
        if (!m->hwnd || !m->bits || !m->presented || !real_IsWindowVisible(m->hwnd)) continue;
        for (int y = 0; y < m->h; y++) {
            int sy = m->rc.top + y;
            if (sy < 0 || sy >= sh) continue;
            for (int x = 0; x < m->w; x++) {
                int sx = m->rc.left + x;
                DWORD px = m->bits[y * m->w + x];
                if (sx >= 0 && sx < sw && (px & 0xffffff) != KEY_BGRX) img[sy * sw + sx] = px & 0xffffff;
            }
        }
    }
    char path[MAX_PATH], name[64];
    sprintf(name, "shots\\frame_%04d.bmp", g_shots_n);
    game_path(path, name);
    write_bmp(path, img, sw, sh);
    free(img);

    DWORD *pic = (DWORD *)malloc((size_t)cur->pw * cur->ph * 4);
    if (pic) {
        for (int y = 0; y < cur->ph; y++)
            for (int x = 0; x < cur->pw; x++) {
                DWORD p = cur->pbits[y * cur->pw + x], a = p >> 24;
                DWORD bg = ((x >> 3) + (y >> 3)) & 1 ? 0x60 : 0xa0, r = 0;
                for (int s = 0; s < 24; s += 8) r |= (((p >> s) & 0xff) + bg * (255 - a) / 255) << s;
                pic[y * cur->pw + x] = r;
            }
        sprintf(name, "shots\\window_%04d.bmp", g_shots_n);
        game_path(path, name);
        write_bmp(path, pic, cur->pw, cur->ph);
        free(pic);
    }
    g_shots_n++;
}

/* the game's picture of the window -> the layered window, placed at its (scaled) position */
static void mate_present(Mate *m)
{
    if (!m->bits) return;
    int px = to_phys(m->rc.left), py = to_phys(m->rc.top);
    int pw = to_phys(m->rc.right) - px, ph = to_phys(m->rc.bottom) - py;
    if (pw <= 0 || ph <= 0) return;
    if (!m->pdc || pw != m->pw || ph != m->ph) {
        if (!make_dib(pw, ph, &m->pdc, &m->pdib, &m->pdib_old, &m->pbits)) return;
        m->pw = pw;
        m->ph = ph;
    }
    scale_picture(m);
    POINT dst = { px, py }, src = { 0, 0 };
    SIZE size = { pw, ph };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    if (!UpdateLayeredWindow(m->hwnd, NULL, &dst, &size, m->pdc, &src, 0, &blend, ULW_ALPHA))
        log_line("UpdateLayeredWindow %p failed: %lu", (void *)m->hwnd, GetLastError());
    log_debug("present %p at %ld,%ld %ldx%ld", (void *)m->hwnd, m->rc.left, m->rc.top, m->rc.right - m->rc.left,
              m->rc.bottom - m->rc.top);
    m->moved = FALSE;
    m->presented = TRUE;
    dump_frame(m);
}

/* windows the game invalidated without UpdateWindow: paint them; windows it moved without repainting them: move
   them on the screen as they are */
static void flush_moves(void)
{
    /* WM_PAINT and SetWindowPos send messages to mate_proc, which flushes again: one flush at a time */
    static BOOL busy;
    if (busy) return;
    busy = TRUE;
    for (int i = 0; i < MAX_MATES; i++) {
        Mate *m = &g_mates[i];
        if (m->hwnd && m->dirty) {
            m->dirty = FALSE;
            SendMessageA(m->hwnd, WM_PAINT, 0, 0);
        }
        if (!m->hwnd || !m->moved || !m->presented) continue;
        m->moved = FALSE;
        log_debug("move without paint %p to %ld,%ld", (void *)m->hwnd, m->rc.left, m->rc.top);
        real_SetWindowPos(m->hwnd, NULL, to_phys(m->rc.left), to_phys(m->rc.top), 0, 0,
                          SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
    }
    busy = FALSE;
}

/* ---- window procedures: mouse positions in, moves out ---- */

/* client-area mouse messages carry client coordinates: physical -> logical */
static LPARAM mouse_to_log(UINT msg, LPARAM lp)
{
    if (msg < WM_MOUSEFIRST || msg > WM_MOUSELAST || msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) return lp;
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    return MAKELPARAM(to_log(x), to_log(y));
}

static LRESULT CALLBACK mate_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    lp = mouse_to_log(msg, lp);
    LRESULT r = CallWindowProcA(g_mate_proc, hwnd, msg, wp, lp);
    if (msg == WM_NCDESTROY) {
        Mate *m = find_mate(hwnd);
        if (m) mate_free(m);
    }
    flush_moves();
    return r;
}

/* the animation tick (100 ms timer on "trail"): late ticks are logged, a summary every minute */
static void tick_stats(void)
{
    static DWORD last, minute_start, n, late, worst;
    DWORD now = GetTickCount();
    if (last) {
        DWORD gap = now - last;
        n++;
        if (gap > 250) late++;
        if (gap > worst) worst = gap;
        if (gap > 500) log_line("animation tick late: %lu ms", gap);
    } else {
        minute_start = now;
    }
    last = now;
    if (now - minute_start >= 60000) {
        log_line("animation ticks in the last minute: %lu, %lu over 250 ms, longest gap %lu ms", n, late, worst);
        minute_start = now;
        n = late = worst = 0;
    }
}

static LRESULT CALLBACK trail_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_TIMER) {
        tick_stats();
        log_debug("tick");
    }
    LRESULT r = CallWindowProcA(g_trail_proc, hwnd, msg, wp, lp);
    flush_moves();
    return r;
}

static ATOM WINAPI my_RegisterClassA(const WNDCLASSA *wc)
{
    WNDCLASSA c = *wc;
    if (HIWORD(c.lpszClassName) && !lstrcmpiA(c.lpszClassName, "CHsmate")) {
        g_mate_proc = c.lpfnWndProc;
        c.lpfnWndProc = mate_proc;
    } else if (HIWORD(c.lpszClassName) && !lstrcmpiA(c.lpszClassName, "trail")) {
        g_trail_proc = c.lpfnWndProc;
        c.lpfnWndProc = trail_proc;
    }
    return real_RegisterClassA(&c);
}

/* ---- dialogs ---- */

static INT_PTR CALLBACK dialog_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    DLGPROC proc = (DLGPROC)GetPropA(hwnd, PROP_PROC);
    if (!proc) {
        proc = g_pending_dlgproc;
        SetPropA(hwnd, PROP_PROC, (HANDLE)proc);
        if (g_pending_picture) SetPropA(hwnd, PROP_PICTURE, (HANDLE)1);
    }
    BOOL picture = GetPropA(hwnd, PROP_PICTURE) != NULL;
    if (picture) lp = mouse_to_log(msg, lp);
    INT_PTR r = proc ? proc(hwnd, msg, wp, lp) : FALSE;
    if (msg == WM_INITDIALOG && !picture) {
        RECT wa, rc;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        real_GetWindowRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        real_SetWindowPos(hwnd, NULL, wa.left + (wa.right - wa.left - w) / 2, wa.top + (wa.bottom - wa.top - h) / 2,
                          0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    } else if (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL && !r && !picture) {
        EndDialog(hwnd, IDCANCEL);
        r = TRUE;
    } else if (msg == WM_NCDESTROY) {
        RemovePropA(hwnd, PROP_PROC);
        RemovePropA(hwnd, PROP_PICTURE);
        if (g_pic.hwnd == hwnd) {
            free_dib(&g_pic.dc, &g_pic.dib, &g_pic.dib_old);
            g_pic.hwnd = NULL;
        }
    }
    return r;
}

static INT_PTR WINAPI my_DialogBoxParamA(HINSTANCE inst, LPCSTR tmpl, HWND owner, DLGPROC proc, LPARAM param)
{
    log_debug("dialog %u", (unsigned)(ULONG_PTR)tmpl);
    g_pending_dlgproc = proc;
    g_pending_picture = !HIWORD(tmpl) && LOWORD(tmpl) == DLG_PICTURE;
    return real_DialogBoxParamA(inst, tmpl, owner, dialog_proc, param);
}

/* ---- window geometry ---- */

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                      HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    if (!HIWORD(cls) || lstrcmpiA(cls, "CHsmate"))
        return real_CreateWindowExA(ex, cls, title, style, x, y, w, h, parent, menu, inst, param);
    SetRect(&g_create_rc, x, y, x + w, y + h);
    g_creating = TRUE;
    HWND hwnd = real_CreateWindowExA(ex | WS_EX_LAYERED, cls, title, style, to_phys(x), to_phys(y),
                                     to_phys(x + w) - to_phys(x), to_phys(y + h) - to_phys(y), parent, menu, inst, param);
    if (hwnd) mate_of(hwnd);
    g_creating = FALSE;
    return hwnd;
}

static BOOL WINAPI my_GetWindowRect(HWND hwnd, LPRECT r)
{
    Mate *m = mate_of(hwnd);
    if (m) {
        *r = m->rc;
        return TRUE;
    }
    BOOL ok = FALSE;
    if (is_foreign(hwnd))
        ok = SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, r, sizeof *r));
    if (!ok) ok = real_GetWindowRect(hwnd, r);
    if (ok) rect_to_log(r);
    return ok;
}

static BOOL WINAPI my_GetClientRect(HWND hwnd, LPRECT r)
{
    Mate *m = mate_of(hwnd);
    if (m) {
        SetRect(r, 0, 0, m->rc.right - m->rc.left, m->rc.bottom - m->rc.top);
        return TRUE;
    }
    BOOL ok = real_GetClientRect(hwnd, r);
    if (ok) rect_to_log(r);
    return ok;
}

static BOOL WINAPI my_SetWindowPos(HWND hwnd, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    log_trace("SetWindowPos %p after %p %d,%d %dx%d flags 0x%x", (void *)hwnd, (void *)after, x, y, cx, cy, flags);
    if (has_class(hwnd, "trail")) return TRUE;
    Mate *m = mate_of(hwnd);
    if (!m) {
        if (!(flags & SWP_NOMOVE)) x = to_phys(x), y = to_phys(y);
        if (!(flags & SWP_NOSIZE)) cx = to_phys(cx), cy = to_phys(cy);
        return real_SetWindowPos(hwnd, after, x, y, cx, cy, flags);
    }
    RECT rc = m->rc;
    if (!(flags & SWP_NOMOVE)) OffsetRect(&rc, x - rc.left, y - rc.top);
    if (!(flags & SWP_NOSIZE)) rc.right = rc.left + cx, rc.bottom = rc.top + cy;
    if (!EqualRect(&rc, &m->rc)) {
        m->rc = rc;
        m->moved = TRUE;
    }
    /* the position reaches the screen with the next picture (or flush_moves); order and visibility now */
    if (!(flags & SWP_NOZORDER) || (flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW)))
        return real_SetWindowPos(hwnd, after, 0, 0, 0, 0, flags | SWP_NOMOVE | SWP_NOSIZE);
    return TRUE;
}

static BOOL WINAPI my_MoveWindow(HWND hwnd, int x, int y, int w, int h, BOOL repaint)
{
    log_trace("MoveWindow %p %d,%d %dx%d", (void *)hwnd, x, y, w, h);
    if (has_class(hwnd, "trail")) return TRUE;
    if (mate_of(hwnd))
        return my_SetWindowPos(hwnd, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | (repaint ? 0 : SWP_NOREDRAW));
    return real_MoveWindow(hwnd, to_phys(x), to_phys(y), to_phys(w), to_phys(h), repaint);
}

static BOOL WINAPI my_InvalidateRect(HWND hwnd, const RECT *r, BOOL erase)
{
    Mate *m = find_mate(hwnd);
    if (m) m->dirty = TRUE;
    if (r && hwnd) {
        RECT p = { to_phys(r->left), to_phys(r->top), to_phys(r->right), to_phys(r->bottom) };
        return real_InvalidateRect(hwnd, &p, erase);
    }
    return real_InvalidateRect(hwnd, r, erase);
}

static BOOL WINAPI my_UpdateWindow(HWND hwnd)
{
    Mate *m = find_mate(hwnd);
    if (!m || !m->dirty) return real_UpdateWindow(hwnd);
    m->dirty = FALSE;
    SendMessageA(hwnd, WM_PAINT, 0, 0);
    return TRUE;
}

static BOOL WINAPI my_GetUpdateRect(HWND hwnd, LPRECT r, BOOL erase)
{
    BOOL res = real_GetUpdateRect(hwnd, r, erase);
    if (r) rect_to_log(r);
    return res;
}

static BOOL WINAPI my_IsWindowVisible(HWND hwnd)
{
    if (!real_IsWindowVisible(hwnd)) return FALSE;
    if (!is_foreign(hwnd)) return TRUE;
    DWORD cloaked = 0;
    return !(SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked);
}

/* ---- painting ---- */

static HDC WINAPI my_BeginPaint(HWND hwnd, LPPAINTSTRUCT ps)
{
    Mate *m = mate_of(hwnd);
    log_trace("BeginPaint %p%s", (void *)hwnd, m ? " (mate)" : "");
    if (!m && GetPropA(hwnd, PROP_PICTURE)) {
        if (!real_BeginPaint(hwnd, &g_pic.ps)) return NULL;
        RECT rc;
        real_GetClientRect(hwnd, &rc);
        int w = to_log(rc.right), h = to_log(rc.bottom);
        *ps = g_pic.ps;
        if (w <= 0 || h <= 0) return ps->hdc;
        if (!g_pic.dc || w != g_pic.w || h != g_pic.h) {
            if (!make_dib(w, h, &g_pic.dc, &g_pic.dib, &g_pic.dib_old, &g_pic.bits)) return ps->hdc;
            g_pic.w = w;
            g_pic.h = h;
        }
        g_pic.hwnd = hwnd;
        FillRect(g_pic.dc, &(RECT){ 0, 0, w, h }, GetSysColorBrush(COLOR_3DFACE));
        ps->hdc = g_pic.dc;
        ps->fErase = FALSE;
        SetRect(&ps->rcPaint, 0, 0, w, h);
        return g_pic.dc;
    }
    if (!m) return real_BeginPaint(hwnd, ps);
    m->dirty = FALSE;                   /* BeginPaint validates the window, as in Windows */
    if (!real_BeginPaint(hwnd, &m->ps)) return NULL;
    if (!mate_paint_target(m)) {
        *ps = m->ps;
        return ps->hdc;
    }
    *ps = m->ps;
    ps->hdc = m->dc;
    ps->fErase = FALSE;
    SetRect(&ps->rcPaint, 0, 0, m->w, m->h);
    return m->dc;
}

static BOOL WINAPI my_EndPaint(HWND hwnd, const PAINTSTRUCT *ps)
{
    if (hwnd == g_pic.hwnd && g_pic.dc && ps->hdc == g_pic.dc) {
        RECT rc;
        real_GetClientRect(hwnd, &rc);
        GdiFlush();
        HDC dc = g_pic.ps.hdc;
        SetStretchBltMode(dc, g_smooth ? HALFTONE : COLORONCOLOR);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, 0, 0, rc.right, rc.bottom, g_pic.dc, 0, 0, g_pic.w, g_pic.h, SRCCOPY);
        return real_EndPaint(hwnd, &g_pic.ps);
    }
    Mate *m = find_mate(hwnd);
    if (!m || ps->hdc != m->dc) return real_EndPaint(hwnd, ps);
    GdiFlush();
    mate_present(m);
    return real_EndPaint(hwnd, &m->ps);
}

static HDC WINAPI my_GetDC(HWND hwnd)
{
    HDC dc = real_GetDC(hwnd);
    if (dc && (!hwnd || hwnd == GetDesktopWindow())) {
        for (int i = 0; i < MAX_SCREEN_DCS; i++)
            if (!g_screen_dcs[i]) {
                g_screen_dcs[i] = dc;
                break;
            }
    } else if (dc && find_mate(hwnd)) {
        log_debug("GetDC on mate window %p", (void *)hwnd);
    }
    return dc;
}

static int WINAPI my_ReleaseDC(HWND hwnd, HDC dc)
{
    for (int i = 0; i < MAX_SCREEN_DCS; i++)
        if (g_screen_dcs[i] == dc) g_screen_dcs[i] = NULL;
    return real_ReleaseDC(hwnd, dc);
}

static BOOL is_screen_dc(HDC dc)
{
    for (int i = 0; i < MAX_SCREEN_DCS; i++)
        if (dc && g_screen_dcs[i] == dc) return TRUE;
    return FALSE;
}

/* a copy of the screen becomes the key colour; nothing is drawn on the screen itself */
static BOOL WINAPI my_BitBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD rop)
{
    if (is_screen_dc(dst)) return TRUE;
    if (src && is_screen_dc(src)) {
        RECT r = { x, y, x + w, y + h };
        FillRect(dst, &r, g_key_brush);
        return TRUE;
    }
    return real_BitBlt(dst, x, y, w, h, src, sx, sy, rop);
}

/* repainting every window before a screen copy: not needed any more, and slow (it waits on every program) */
static BOOL WINAPI my_EnumWindows(WNDENUMPROC proc, LPARAM lp)
{
    if ((ULONG_PTR)proc == FELIX_REPAINT_ENUM_PROC) return TRUE;
    return real_EnumWindows(proc, lp);
}

/* ---- the screen as the game sees it ---- */

static BOOL WINAPI my_GetCursorPos(LPPOINT p)
{
    BOOL ok = real_GetCursorPos(p);
    if (ok) p->x = to_log(p->x), p->y = to_log(p->y);
    return ok;
}

static int WINAPI my_GetDeviceCaps(HDC dc, int index)
{
    int v = real_GetDeviceCaps(dc, index);
    return index == HORZRES || index == VERTRES ? to_log(v) : v;
}

static BOOL WINAPI my_SystemParametersInfoA(UINT action, UINT param, PVOID data, UINT ini)
{
    BOOL ok = real_SystemParametersInfoA(action, param, data, ini);
    if (ok && action == SPI_GETWORKAREA && data) rect_to_log((RECT *)data);
    return ok;
}

static BOOL WINAPI my_TrackPopupMenu(HMENU menu, UINT flags, int x, int y, int res, HWND hwnd, const RECT *r)
{
    return real_TrackPopupMenu(menu, flags, to_phys(x), to_phys(y), res, hwnd, r);
}

/* ---- settings ---- */

static void read_settings(void)
{
    char v[32];
    int sh = GetSystemMetrics(SM_CYSCREEN);
    GetPrivateProfileStringA("Display", "Scale", "auto", v, sizeof v, g_ini);
    double s = atof(v);
    if (s < 1.0 || s > 8.0) {
        /* auto: the mate as large as on the 1024x768 screens of 1999, in steps of a half */
        s = floor(sh / 768.0 * 2 + 0.5) / 2;
        if (s < 1.0) s = 1.0;
    }
    g_scale = s;
    GetPrivateProfileStringA("Display", "Filter", "auto", v, sizeof v, g_ini);
    g_smooth = !lstrcmpiA(v, "smooth") || (lstrcmpiA(v, "nearest") && g_scale != floor(g_scale));
    log_line("screen %dx%d, scale %.2f (game sees %dx%d), %s filter", GetSystemMetrics(SM_CXSCREEN), sh, g_scale,
             to_log(GetSystemMetrics(SM_CXSCREEN)), to_log(sh), g_smooth ? "smooth" : "nearest");

    if (GetEnvironmentVariableA("FELIX_SHOTS", v, sizeof v)) {
        g_shots_every = (DWORD)atoi(v);
        if (GetEnvironmentVariableA("FELIX_SHOTS_MAX", v, sizeof v)) g_shots_max = (DWORD)atoi(v);
        char dir[MAX_PATH];
        game_path(dir, "shots");
        CreateDirectoryA(dir, NULL);
    }
}

void screen_install_hooks(HMODULE exe)
{
    /* before any window exists: our scale replaces Windows' DPI stretching */
    HMODULE user32 = GetModuleHandleA("user32.dll");
    BOOL (WINAPI *set_ctx)(HANDLE) = (BOOL (WINAPI *)(HANDLE))GetProcAddress(user32, "SetProcessDpiAwarenessContext");
    if (!(set_ctx && set_ctx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))) SetProcessDPIAware();

    g_pid = GetCurrentProcessId();
    g_key_brush = CreateSolidBrush(KEY_RGB);
    read_settings();

#define HOOK(dll, fn) hook_iat(exe, dll, #fn, my_##fn, (void **)&real_##fn)
    HOOK("user32.dll", RegisterClassA);
    HOOK("user32.dll", CreateWindowExA);
    HOOK("user32.dll", GetWindowRect);
    HOOK("user32.dll", GetClientRect);
    HOOK("user32.dll", MoveWindow);
    HOOK("user32.dll", SetWindowPos);
    HOOK("user32.dll", InvalidateRect);
    HOOK("user32.dll", GetUpdateRect);
    HOOK("user32.dll", UpdateWindow);
    HOOK("user32.dll", DialogBoxParamA);
    HOOK("user32.dll", IsWindowVisible);
    HOOK("user32.dll", BeginPaint);
    HOOK("user32.dll", EndPaint);
    HOOK("user32.dll", GetDC);
    HOOK("user32.dll", ReleaseDC);
    HOOK("user32.dll", EnumWindows);
    HOOK("user32.dll", GetCursorPos);
    HOOK("user32.dll", SystemParametersInfoA);
    HOOK("user32.dll", TrackPopupMenu);
    HOOK("gdi32.dll", BitBlt);
    HOOK("gdi32.dll", GetDeviceCaps);
#undef HOOK
    /* the hooks call these themselves even where the game does not import them */
    if (!real_IsWindowVisible) real_IsWindowVisible = IsWindowVisible;
}
