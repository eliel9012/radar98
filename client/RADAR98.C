/*
 * Radar 98 - radar de aviões ADS-B para Windows 95/98/ME.
 * Lê o gateway radar98.py (HTTP/1.0, texto windows-1252 separado por TAB).
 * Compilar com Open Watcom: veja build.sh / BUILDOW.BAT.
 *
 * Copyright (c) 2026 Eliel9012 - licença MIT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define APP_NAME     "Radar 98"
#define APP_VERSION  "1.2"
#define MAX_PLANES   400
#define MAX_PLACES   64
#define MAX_TRAIL    16
#define NO_VALUE     (-99999)
#define ALT_GROUND   (-1000)
#define WM_APP_DATA  (WM_APP + 1)
#define WM_APP_PHOTO (WM_APP + 2)
#define TIMER_PHOTO  1
#define TIMER_FLASH  2
#define TIMER_ALERT  3
#define MAX_ALERTED  256
#define MAX_QUEUE    8
#define ALERT_SHOW   60000
#define PHOTO_W      180
#define PHOTO_H      120
#define PANEL_W      404
#define TOP_H        44
#define STATUS_H     22
#define HEAD_H       20
#define DETAIL_H     322
#define ROW_H        18
#define PI           3.14159265358979

#define ID_LIST      100
#define CMD_REFRESH  200
#define CMD_EXIT     201
#define CMD_ZOOMIN   202
#define CMD_ZOOMOUT  203
#define CMD_TRAILS   204
#define CMD_PLACES   205
#define CMD_LABELS   206
#define CMD_DESELECT 207
#define CMD_ABOUT    208
#define CMD_ALERTS   209

typedef struct {
    char hex[8], flight[12], reg[16], type[8], desc[48], op[48], country[32], cat[4], emerg[16], squawk[8], rare[24];
    int alt, gs, track, rate, seen, has_pos;
    double lat, lon, dist, brg, rssi;
    int ntrail;
    float tlat[MAX_TRAIL], tlon[MAX_TRAIL];
} PLANE;

typedef struct {
    char name[40];
    double lat, lon;
} PLACE;

/* colunas da lista: chave de ordenação, título, largura (0 = o que sobrar) */
enum { COL_FLIGHT, COL_TYPE, COL_ALT, COL_GS, COL_DIST, COL_SQK, NCOLS };
static const char *g_col_title[NCOLS] = { "Voo", "Tipo", "Altitude", "Vel.", "Dist.", "Squawk" };
static const int g_col_w[NCOLS] = { 0, 46, 64, 42, 46, 60 };

static HINSTANCE g_inst;
static HWND g_main, g_scope, g_list;
static HFONT g_font, g_bold, g_big, g_title, g_small;
static HICON g_icon, g_icon_small;
static HANDLE g_wake;
static char g_host[128] = "192.168.78.1";
static int g_port = 9871;
static int g_refresh = 5;
static int g_range_idx = 4;
static int g_trails = 1, g_places_on = 1, g_labels = 1;
/* avisos: emergência ou avião raro; cada hex avisa uma vez por sessão */
static int g_alerts = 1;
static char g_alerted[MAX_ALERTED][8];
static int g_nalerted = 0;
static char g_queue[MAX_QUEUE][8];
static int g_nqueue = 0;
static DWORD g_alert_since = 0;
static int g_flash_left = 0;
static RECT g_alert_rc, g_alert_close;
static int g_sort = COL_DIST, g_sort_desc = 0;
static int g_win_w = 980, g_win_h = 720;
static PLANE g_planes[MAX_PLANES];
static int g_nplanes = 0;
static int g_order[MAX_PLANES];
static PLACE g_place[MAX_PLACES];
static int g_nplaces = 0;
static double g_lat0 = 0, g_lon0 = 0;          /* vem do gateway */
static int g_have_rx = 0;
static char g_sel[8] = "";
static char g_status[200] = "Conectando ao gateway...";
static char g_updated[16] = "";
static int g_error = 0;
static int g_unique = 0, g_maxrange = 0;
static int g_scope_size = 0;
static RECT g_btn_in, g_btn_out;
static int g_suppress_sel = 0;
static char g_ini[MAX_PATH];

/* foto do planespotters.net da aeronave selecionada (vem do gateway já em BMP) */
enum { PH_NONE, PH_LOADING, PH_OK, PH_NOTHING, PH_LATER, PH_ERROR };
typedef struct {
    char hex[8];
    char *data;
    int len;
} PHOTO_REPLY;
static char g_photo_hex[8] = "";
static int g_photo_state = PH_NONE;
static char *g_photo_data = NULL;          /* resposta inteira; bmi e bits apontam para dentro dela */
static BITMAPINFO *g_photo_bmi = NULL;
static const char *g_photo_bits = NULL;
static char g_photo_by[80] = "";

static const int g_ranges[] = { 10, 25, 50, 100, 200, 300, 400, 600 };
#define NRANGES ((int)(sizeof(g_ranges) / sizeof(g_ranges[0])))

/* ------------------------------------------------------------------ util */

static void copyz(char *dst, const char *src, int size)
{
    strncpy(dst, src ? src : "", size - 1);
    dst[size - 1] = '\0';
}

static int split_tabs(char *line, char **fields, int max)
{
    int n = 0;
    char *p = line;
    fields[n++] = p;
    while (*p && n < max) {
        if (*p == '\t') {
            *p = '\0';
            fields[n++] = p + 1;
        }
        p++;
    }
    return n;
}

static char *next_line(char **cursor)
{
    char *start = *cursor, *p;
    if (!start || !*start) return NULL;
    p = start;
    while (*p && *p != '\n') p++;
    if (*p == '\n') {
        if (p > start && p[-1] == '\r') p[-1] = '\0';
        *p = '\0';
        *cursor = p + 1;
    } else {
        *cursor = p;
    }
    return start;
}

static int int_or_none(const char *s)
{
    return (s && *s) ? atoi(s) : NO_VALUE;
}

/* 37000 -> "37.000" */
static void thousands(char *out, int value)
{
    char tmp[24];
    int len, i, j = 0, neg = value < 0;
    sprintf(tmp, "%d", neg ? -value : value);
    len = (int)strlen(tmp);
    if (neg) out[j++] = '-';
    for (i = 0; i < len; i++) {
        out[j++] = tmp[i];
        if ((len - i - 1) % 3 == 0 && i < len - 1) out[j++] = '.';
    }
    out[j] = '\0';
}

static const char *plane_name(const PLANE *p)
{
    if (p->flight[0]) return p->flight;
    if (p->reg[0]) return p->reg;
    return p->hex;
}

static int is_emergency(const PLANE *p)
{
    return p->emerg[0] || !strcmp(p->squawk, "7500") || !strcmp(p->squawk, "7600") || !strcmp(p->squawk, "7700");
}

static PLANE *find_plane(const char *hex)
{
    int i;
    for (i = 0; i < g_nplanes; i++)
        if (!strcmp(g_planes[i].hex, hex)) return &g_planes[i];
    return NULL;
}

/* ------------------------------------------------------------------ cores */

static COLORREF hsl(double h, double s, double l)
{
    double c = (1 - fabs(2 * l - 1)) * s, x, m, r, g, b;
    double hp = fmod(h, 360.0) / 60.0;
    x = c * (1 - fabs(fmod(hp, 2.0) - 1));
    m = l - c / 2;
    if (hp < 1)      { r = c; g = x; b = 0; }
    else if (hp < 2) { r = x; g = c; b = 0; }
    else if (hp < 3) { r = 0; g = c; b = x; }
    else if (hp < 4) { r = 0; g = x; b = c; }
    else if (hp < 5) { r = x; g = 0; b = c; }
    else             { r = c; g = 0; b = x; }
    return RGB((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255));
}

/* Mesma ideia do tar1090: laranja perto do chão, verde, azul e roxo lá em cima. */
static COLORREF alt_color(int alt)
{
    double h;
    if (alt == ALT_GROUND) return RGB(150, 150, 150);
    if (alt == NO_VALUE) return RGB(200, 200, 200);
    if (alt < 0) alt = 0;
    if (alt <= 8000) h = 20 + alt * 52.0 / 8000;
    else if (alt <= 11000) h = 72 + (alt - 8000) * 68.0 / 3000;
    else if (alt <= 40000) h = 140 + (alt - 11000) * 160.0 / 29000;
    else h = 300;
    return hsl(h, 0.85, 0.55);
}

static COLORREF mix(COLORREF a, COLORREF b, int pct)
{
    return RGB((GetRValue(a) * (100 - pct) + GetRValue(b) * pct) / 100,
               (GetGValue(a) * (100 - pct) + GetGValue(b) * pct) / 100,
               (GetBValue(a) * (100 - pct) + GetBValue(b) * pct) / 100);
}

#define C_NAVY      RGB(0x12, 0x2B, 0x45)
#define C_NAVY2     RGB(0x1C, 0x3F, 0x63)
#define C_SCOPE     RGB(0x07, 0x1A, 0x16)
#define C_SCOPE2    RGB(0x0C, 0x26, 0x20)
#define C_RING      RGB(0x2A, 0x7A, 0x5C)
#define C_RINGTXT   RGB(0x5F, 0xC0, 0x96)
#define C_GRID      RGB(0x17, 0x44, 0x36)
#define C_PLACE     RGB(0x7E, 0x9C, 0x92)
#define C_SELECT    RGB(0xFF, 0xD8, 0x40)
#define C_PANEL     RGB(0xF4, 0xF6, 0xF9)
#define C_LINE      RGB(0xD5, 0xDC, 0xE4)
#define C_TEXT      RGB(0x1E, 0x29, 0x36)
#define C_MUTED     RGB(0x6B, 0x78, 0x88)
#define C_ROWALT    RGB(0xF2, 0xF5, 0xF8)
#define C_ROWSEL    RGB(0x2A, 0x6E, 0xB0)
#define C_RED       RGB(0xD9, 0x2D, 0x20)

/* ------------------------------------------------------------------ desenho */

static HFONT make_font(int height, int weight, const char *face)
{
    return CreateFont(height, 0, 0, 0, weight, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                      CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}

static void fill_rect(HDC dc, int l, int t, int r, int b, COLORREF color)
{
    RECT rc;
    HBRUSH br = CreateSolidBrush(color);
    SetRect(&rc, l, t, r, b);
    FillRect(dc, &rc, br);
    DeleteObject(br);
}

static void round_box(HDC dc, int l, int t, int r, int b, int radius, COLORREF fill, COLORREF border)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    RoundRect(dc, l, t, r, b, radius, radius);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

static void text_at(HDC dc, HFONT font, COLORREF color, RECT *r, const char *text, UINT flags)
{
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawText(dc, text, -1, r, flags | DT_NOPREFIX);
    SelectObject(dc, old);
}

static void text_xy(HDC dc, HFONT font, COLORREF color, int x, int y, const char *text)
{
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    TextOut(dc, x, y, text, (int)strlen(text));
    SelectObject(dc, old);
}

static void line(HDC dc, int x0, int y0, int x1, int y1)
{
    MoveToEx(dc, x0, y0, NULL);
    LineTo(dc, x1, y1);
}

/* ------------------------------------------------------------------ rede */

static char *http_get_n(const char *path, int *out_len)
{
    SOCKET s;
    struct sockaddr_in addr;
    struct hostent *he;
    unsigned long ip;
    char head[256];
    char *buf, *body;
    int cap = 16384, len = 0, n, ms = 10000;

    ip = inet_addr(g_host);
    if (ip == INADDR_NONE) {
        he = gethostbyname(g_host);
        if (!he) return NULL;
        memcpy(&ip, he->h_addr_list[0], 4);
    }
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) return NULL;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof(ms));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof(ms));
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)g_port);
    addr.sin_addr.s_addr = ip;
    if (connect(s, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        closesocket(s);
        return NULL;
    }
    sprintf(head, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: Radar98/" APP_VERSION "\r\n\r\n", path, g_host);
    if (send(s, head, (int)strlen(head), 0) <= 0) {
        closesocket(s);
        return NULL;
    }
    buf = (char *)malloc(cap + 1);
    if (!buf) {
        closesocket(s);
        return NULL;
    }
    for (;;) {
        if (len == cap) {
            char *bigger;
            cap *= 2;
            bigger = (char *)realloc(buf, cap + 1);
            if (!bigger) break;
            buf = bigger;
        }
        n = recv(s, buf + len, cap - len, 0);
        if (n <= 0) break;
        len += n;
    }
    closesocket(s);
    buf[len] = '\0';
    body = strstr(buf, "\r\n\r\n");
    if (!body || strncmp(buf, "HTTP/1.", 7) || strncmp(buf + 9, "200", 3)) {
        free(buf);
        return NULL;
    }
    body += 4;
    len -= (int)(body - buf);
    memmove(buf, body, len);
    buf[len] = '\0';
    if (out_len) *out_len = len;
    return buf;
}

static char *http_get(const char *path)
{
    return http_get_n(path, NULL);
}

static DWORD WINAPI poll_thread(LPVOID unused)
{
    (void)unused;
    for (;;) {
        char *data = http_get("/radar");
        PostMessage(g_main, WM_APP_DATA, 0, (LPARAM)data);
        WaitForSingleObject(g_wake, (DWORD)g_refresh * 1000);
    }
}

static DWORD WINAPI photo_thread(LPVOID arg)
{
    PHOTO_REPLY *reply = (PHOTO_REPLY *)arg;
    char path[64];
    sprintf(path, "/foto?hex=%s", reply->hex);
    reply->data = http_get_n(path, &reply->len);
    PostMessage(g_main, WM_APP_PHOTO, 0, (LPARAM)reply);
    return 0;
}

/* ------------------------------------------------------------------ dados */

static void parse_trail(char **f, int n)
{
    PLANE *p = find_plane(f[1]);
    int i;
    if (!p) return;
    p->ntrail = 0;
    for (i = 2; i < n && p->ntrail < MAX_TRAIL; i++) {
        char *comma = strchr(f[i], ',');
        if (!comma) continue;
        p->tlat[p->ntrail] = (float)atof(f[i]);
        p->tlon[p->ntrail] = (float)atof(comma + 1);
        p->ntrail++;
    }
}

static void parse_plane(char **f, int n)
{
    PLANE *p;
    if (n < 21 || g_nplanes >= MAX_PLANES) return;
    p = &g_planes[g_nplanes++];
    memset(p, 0, sizeof(*p));
    copyz(p->hex, f[1], sizeof(p->hex));
    copyz(p->flight, f[2], sizeof(p->flight));
    copyz(p->reg, f[3], sizeof(p->reg));
    copyz(p->type, f[4], sizeof(p->type));
    copyz(p->desc, f[5], sizeof(p->desc));
    p->alt = !strcmp(f[6], "chao") ? ALT_GROUND : int_or_none(f[6]);
    p->gs = int_or_none(f[7]);
    p->track = int_or_none(f[8]);
    p->rate = int_or_none(f[9]);
    copyz(p->squawk, f[10], sizeof(p->squawk));
    p->has_pos = f[11][0] && f[12][0];
    p->lat = atof(f[11]);
    p->lon = atof(f[12]);
    p->dist = f[13][0] ? atof(f[13]) : -1;
    p->brg = atof(f[14]);
    p->seen = int_or_none(f[15]);
    p->rssi = f[16][0] ? atof(f[16]) : 0;
    copyz(p->op, f[17], sizeof(p->op));
    copyz(p->country, f[18], sizeof(p->country));
    copyz(p->cat, f[19], sizeof(p->cat));
    copyz(p->emerg, f[20], sizeof(p->emerg));
    if (n >= 22) copyz(p->rare, f[21], sizeof(p->rare));      /* gateway 1.2 */
}

static int compare_value(const PLANE *a, const PLANE *b)
{
    int va, vb;
    switch (g_sort) {
    case COL_FLIGHT: return stricmp(plane_name(a), plane_name(b));
    case COL_TYPE:   return stricmp(a->type, b->type);
    case COL_SQK:    return strcmp(a->squawk, b->squawk);
    case COL_ALT:    va = a->alt; vb = b->alt; break;
    case COL_GS:     va = a->gs; vb = b->gs; break;
    default:         va = a->dist < 0 ? 999999 : (int)(a->dist * 10);
                     vb = b->dist < 0 ? 999999 : (int)(b->dist * 10); break;
    }
    return va < vb ? -1 : va > vb;
}

static int compare_order(const void *x, const void *y)
{
    const PLANE *a = &g_planes[*(const int *)x], *b = &g_planes[*(const int *)y];
    int c = compare_value(a, b);
    /* vazios sempre no fim, qualquer que seja a direção */
    int ea = (g_sort == COL_FLIGHT) ? 0 : (g_sort == COL_TYPE) ? !a->type[0] : (g_sort == COL_SQK) ? !a->squawk[0]
           : (g_sort == COL_ALT) ? a->alt == NO_VALUE : (g_sort == COL_GS) ? a->gs == NO_VALUE : a->dist < 0;
    int eb = (g_sort == COL_FLIGHT) ? 0 : (g_sort == COL_TYPE) ? !b->type[0] : (g_sort == COL_SQK) ? !b->squawk[0]
           : (g_sort == COL_ALT) ? b->alt == NO_VALUE : (g_sort == COL_GS) ? b->gs == NO_VALUE : b->dist < 0;
    if (ea != eb) return ea - eb;
    if (g_sort_desc) c = -c;
    return c ? c : strcmp(a->hex, b->hex);
}

static void fill_list(void)
{
    int i, top = (int)SendMessage(g_list, LB_GETTOPINDEX, 0, 0), sel = -1;
    for (i = 0; i < g_nplanes; i++) g_order[i] = i;
    qsort(g_order, g_nplanes, sizeof(int), compare_order);
    g_suppress_sel = 1;
    SendMessage(g_list, WM_SETREDRAW, FALSE, 0);
    SendMessage(g_list, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < g_nplanes; i++) {
        SendMessage(g_list, LB_ADDSTRING, 0, (LPARAM)g_order[i]);
        if (g_sel[0] && !strcmp(g_planes[g_order[i]].hex, g_sel)) sel = i;
    }
    SendMessage(g_list, LB_SETTOPINDEX, (WPARAM)top, 0);
    if (sel >= 0) SendMessage(g_list, LB_SETCURSEL, (WPARAM)sel, 0);
    SendMessage(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, NULL, FALSE);
    g_suppress_sel = 0;
}

static void ensure_visible(void)
{
    int i, top, visible;
    RECT rc;
    for (i = 0; i < g_nplanes; i++) {
        if (!strcmp(g_planes[g_order[i]].hex, g_sel)) {
            GetClientRect(g_list, &rc);
            visible = rc.bottom / ROW_H;
            top = (int)SendMessage(g_list, LB_GETTOPINDEX, 0, 0);
            g_suppress_sel = 1;
            SendMessage(g_list, LB_SETCURSEL, (WPARAM)i, 0);
            if (i < top || i >= top + visible) SendMessage(g_list, LB_SETTOPINDEX, (WPARAM)(i > 2 ? i - 2 : 0), 0);
            g_suppress_sel = 0;
            return;
        }
    }
    SendMessage(g_list, LB_SETCURSEL, (WPARAM)-1, 0);
}

static void invalidate_panels(void)
{
    RECT rc;
    GetClientRect(g_main, &rc);
    InvalidateRect(g_scope, NULL, FALSE);
    SetRect(&rc, 0, 0, rc.right, TOP_H);
    InvalidateRect(g_main, &rc, FALSE);
    GetClientRect(g_main, &rc);
    rc.left = g_scope_size;
    rc.top = rc.bottom - STATUS_H - DETAIL_H;
    InvalidateRect(g_main, &rc, FALSE);
    GetClientRect(g_main, &rc);
    rc.top = rc.bottom - STATUS_H;
    InvalidateRect(g_main, &rc, FALSE);
}

static void photo_clear(void)
{
    free(g_photo_data);
    g_photo_data = NULL;
    g_photo_bmi = NULL;
    g_photo_bits = NULL;
    g_photo_by[0] = '\0';
    g_photo_hex[0] = '\0';
    g_photo_state = PH_NONE;
}

/* pede a foto só depois de 0,6 s na mesma aeronave: andar pela lista com as setas não gera pedidos */
static void photo_want(void)
{
    if (!strcmp(g_sel, g_photo_hex)) return;
    photo_clear();
    if (g_sel[0]) {
        g_photo_state = PH_LOADING;
        SetTimer(g_main, TIMER_PHOTO, 600, NULL);
    } else KillTimer(g_main, TIMER_PHOTO);
}

static void photo_start(void)
{
    PHOTO_REPLY *reply;
    DWORD tid;
    HANDLE th;
    KillTimer(g_main, TIMER_PHOTO);
    if (!g_sel[0]) return;
    reply = (PHOTO_REPLY *)calloc(1, sizeof(PHOTO_REPLY));
    if (!reply) return;
    copyz(reply->hex, g_sel, sizeof(reply->hex));
    copyz(g_photo_hex, g_sel, sizeof(g_photo_hex));
    th = CreateThread(NULL, 0, photo_thread, reply, 0, &tid);
    if (th) CloseHandle(th);
    else free(reply);
}

static void on_photo(PHOTO_REPLY *reply)
{
    char *nl, *f[4];
    int n;
    if (strcmp(reply->hex, g_photo_hex) || g_photo_state != PH_LOADING) {   /* resposta velha */
        free(reply->data);
        free(reply);
        return;
    }
    g_photo_state = PH_ERROR;
    if (reply->data && (nl = strstr(reply->data, "\r\n")) != NULL) {
        *nl = '\0';
        if (!strncmp(reply->data, "OK\t", 3)) {
            const char *bmp = nl + 2;
            int left = reply->len - (int)(bmp - reply->data);
            const BITMAPFILEHEADER *fh = (const BITMAPFILEHEADER *)bmp;
            const BITMAPINFOHEADER *ih = (const BITMAPINFOHEADER *)(bmp + sizeof(BITMAPFILEHEADER));
            n = split_tabs(reply->data, f, 4);
            if (left > (int)(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) && bmp[0] == 'B' && bmp[1] == 'M' &&
                ih->biSize >= sizeof(BITMAPINFOHEADER) && (ih->biBitCount == 8 || ih->biBitCount == 24) &&
                (long)fh->bfOffBits < left) {
                copyz(g_photo_by, n > 1 ? f[1] : "", sizeof(g_photo_by));
                g_photo_bmi = (BITMAPINFO *)ih;
                g_photo_bits = bmp + fh->bfOffBits;
                g_photo_data = reply->data;
                reply->data = NULL;
                g_photo_state = PH_OK;
            }
        } else if (!strcmp(reply->data, "NADA")) g_photo_state = PH_NOTHING;
        else if (!strcmp(reply->data, "ESPERA")) g_photo_state = PH_LATER;
    }
    free(reply->data);
    free(reply);
    invalidate_panels();
}

static void select_plane(const char *hex)
{
    copyz(g_sel, hex, sizeof(g_sel));
    photo_want();
    ensure_visible();
    invalidate_panels();
}

static int was_alerted(const char *hex)
{
    int i;
    for (i = 0; i < g_nalerted && i < MAX_ALERTED; i++)
        if (!strcmp(g_alerted[i], hex)) return 1;
    return 0;
}

static void alert_pop(void)
{
    if (g_nqueue > 0) {
        memmove(g_queue[0], g_queue[1], (size_t)(MAX_QUEUE - 1) * sizeof(g_queue[0]));
        g_nqueue--;
    }
    g_alert_since = GetTickCount();
    if (!g_nqueue) KillTimer(g_main, TIMER_ALERT);
    InvalidateRect(g_scope, NULL, FALSE);
}

/* depois de cada atualização: avisa (som, janela piscando, faixa no radar) o que for novo */
static void check_alerts(void)
{
    int i, emergency = 0, added = 0;
    if (!g_alerts) return;
    for (i = 0; i < g_nplanes; i++) {
        PLANE *p = &g_planes[i];
        int emerg = is_emergency(p);
        if ((!emerg && !p->rare[0]) || was_alerted(p->hex)) continue;
        copyz(g_alerted[g_nalerted % MAX_ALERTED], p->hex, sizeof(g_alerted[0]));
        g_nalerted++;
        if (g_nqueue == MAX_QUEUE) g_nqueue--;          /* fila cheia: perde o último */
        if (emerg) {                                     /* emergência vai para a frente */
            memmove(g_queue[1], g_queue[0], (size_t)g_nqueue * sizeof(g_queue[0]));
            copyz(g_queue[0], p->hex, sizeof(g_queue[0]));
            g_alert_since = GetTickCount();
            emergency = 1;
        } else copyz(g_queue[g_nqueue], p->hex, sizeof(g_queue[0]));
        if (g_nqueue == 0) g_alert_since = GetTickCount();
        g_nqueue++;
        added = 1;
    }
    if (!added) return;
    MessageBeep(emergency ? MB_ICONHAND : MB_ICONASTERISK);
    SetTimer(g_main, TIMER_ALERT, 1000, NULL);
    if (GetForegroundWindow() != g_main) {
        g_flash_left = 10;
        SetTimer(g_main, TIMER_FLASH, 500, NULL);
    }
}

static void alert_tick(void)
{
    if (!g_nqueue) {
        KillTimer(g_main, TIMER_ALERT);
        return;
    }
    if (GetTickCount() - g_alert_since > ALERT_SHOW) alert_pop();
}

static void flash_tick(void)
{
    if (--g_flash_left <= 0 || GetForegroundWindow() == g_main) {
        KillTimer(g_main, TIMER_FLASH);
        FlashWindow(g_main, FALSE);
        return;
    }
    FlashWindow(g_main, TRUE);
}

static void on_data(char *data)
{
    char *cursor = data, *ln, *f[64];
    int n;
    SYSTEMTIME st;
    if (!data) {
        g_error = 1;
        sprintf(g_status, "Sem resposta do gateway %s:%d - tentando de novo...", g_host, g_port);
        invalidate_panels();
        return;
    }
    ln = next_line(&cursor);
    if (!ln || strncmp(ln, "OK\t", 3)) {
        g_error = 1;
        copyz(g_status, "Resposta inesperada do gateway.", sizeof(g_status));
        free(data);
        invalidate_panels();
        return;
    }
    n = split_tabs(ln, f, 64);
    if (n >= 4 && f[2][0] && f[3][0]) {
        g_lat0 = atof(f[2]);
        g_lon0 = atof(f[3]);
        g_have_rx = 1;
    }
    g_unique = n >= 6 ? atoi(f[5]) : 0;
    g_maxrange = n >= 7 ? atoi(f[6]) : 0;
    g_error = (n >= 8 && f[7][0]) ? 2 : 0;
    if (g_error) sprintf(g_status, "Gateway responde, mas a fonte falhou (%.80s); dados podem estar velhos.", f[7]);
    g_nplanes = 0;
    g_nplaces = 0;
    while ((ln = next_line(&cursor)) != NULL) {
        n = split_tabs(ln, f, 64);
        if (!strcmp(f[0], "A")) parse_plane(f, n);
        else if (!strcmp(f[0], "T") && n > 2) parse_trail(f, n);
        else if (!strcmp(f[0], "P") && n >= 4 && g_nplaces < MAX_PLACES) {
            copyz(g_place[g_nplaces].name, f[1], sizeof(g_place[0].name));
            g_place[g_nplaces].lat = atof(f[2]);
            g_place[g_nplaces].lon = atof(f[3]);
            g_nplaces++;
        }
    }
    free(data);
    GetLocalTime(&st);
    sprintf(g_updated, "%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    if (!g_error) g_status[0] = '\0';
    fill_list();
    check_alerts();
    invalidate_panels();
}

/* ------------------------------------------------------------------ radar */

static int g_cx, g_cy, g_radius;

static double km_per_px(void)
{
    return (double)g_ranges[g_range_idx] / (g_radius > 0 ? g_radius : 1);
}

static void project(double lat, double lon, int *x, int *y)
{
    double ex = (lon - g_lon0) * cos(g_lat0 * PI / 180) * 111.32;
    double ny = (lat - g_lat0) * 110.57;
    double k = 1.0 / km_per_px();
    *x = g_cx + (int)floor(ex * k + 0.5);
    *y = g_cy - (int)floor(ny * k + 0.5);
}

static const POINT g_plane_shape[] = {
    {0, -8}, {1, -6}, {1, -2}, {7, 2}, {7, 3}, {1, 1}, {1, 5}, {3, 7}, {3, 8}, {0, 7},
    {-3, 8}, {-3, 7}, {-1, 5}, {-1, 1}, {-7, 3}, {-7, 2}, {-1, -2}, {-1, -6}
};
#define NSHAPE ((int)(sizeof(g_plane_shape) / sizeof(g_plane_shape[0])))

static void draw_plane_icon(HDC dc, int x, int y, int track, COLORREF fill, COLORREF edge)
{
    POINT pts[NSHAPE];
    double a = (track == NO_VALUE ? 0 : track) * PI / 180, c = cos(a), s = sin(a);
    int i;
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, edge);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    for (i = 0; i < NSHAPE; i++) {
        double px = g_plane_shape[i].x, py = g_plane_shape[i].y;
        pts[i].x = x + (int)floor(px * c - py * s + 0.5);
        pts[i].y = y + (int)floor(px * s + py * c + 0.5);
    }
    Polygon(dc, pts, NSHAPE);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

/* rótulos já desenhados nesta pintura, para não empilhar texto em cima de texto */
static RECT g_label_rc[MAX_PLANES];
static int nlabels;

static int label_free(int x, int y, const char *name)
{
    RECT r, tmp;
    int i, w = (int)strlen(name) * 5 + 4;
    SetRect(&r, x, y, x + (w < 34 ? 34 : w), y + 20);
    for (i = 0; i < nlabels; i++)
        if (IntersectRect(&tmp, &r, &g_label_rc[i])) return 0;
    if (nlabels < MAX_PLANES) g_label_rc[nlabels++] = r;
    return 1;
}

static void draw_button(HDC dc, const RECT *r, const char *label)
{
    RECT rc = *r;
    round_box(dc, r->left, r->top, r->right, r->bottom, 6, C_SCOPE2, C_RING);
    text_at(dc, g_big, C_RINGTXT, &rc, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void paint_scope(HWND hwnd)
{
    PAINTSTRUCT ps;
    RECT rc, tr;
    HDC dc, mem;
    HBITMAP bmp;
    HGDIOBJ oldbmp, oldpen;
    HPEN ring, grid, trailpen;
    HBRUSH hollow = (HBRUSH)GetStockObject(HOLLOW_BRUSH);
    int w, h, i, k, x, y, range = g_ranges[g_range_idx];
    char buf[96];
    PLANE *sel = NULL;

    dc = BeginPaint(hwnd, &ps);
    GetClientRect(hwnd, &rc);
    w = rc.right;
    h = rc.bottom;
    mem = CreateCompatibleDC(dc);
    bmp = CreateCompatibleBitmap(dc, w, h);
    oldbmp = SelectObject(mem, bmp);

    fill_rect(mem, 0, 0, w, h, C_SCOPE);
    g_cx = w / 2;
    g_cy = h / 2;
    g_radius = (w < h ? w : h) / 2 - 18;
    if (g_radius < 40) g_radius = 40;

    /* fundo do círculo um pouco mais claro */
    {
        HBRUSH inner = CreateSolidBrush(C_SCOPE2);
        HGDIOBJ ob = SelectObject(mem, inner), op = SelectObject(mem, GetStockObject(NULL_PEN));
        Ellipse(mem, g_cx - g_radius, g_cy - g_radius, g_cx + g_radius + 1, g_cy + g_radius + 1);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(inner);
    }

    /* grade: cruz e diagonais */
    grid = CreatePen(PS_SOLID, 1, C_GRID);
    oldpen = SelectObject(mem, grid);
    line(mem, g_cx - g_radius, g_cy, g_cx + g_radius, g_cy);
    line(mem, g_cx, g_cy - g_radius, g_cx, g_cy + g_radius);
    k = (int)(g_radius * 0.7071);
    line(mem, g_cx - k, g_cy - k, g_cx + k, g_cy + k);
    line(mem, g_cx - k, g_cy + k, g_cx + k, g_cy - k);
    /* marcas de 10 em 10 graus na borda */
    for (i = 0; i < 360; i += 10) {
        double a = i * PI / 180;
        int len = (i % 30) ? 4 : 8;
        line(mem, g_cx + (int)(sin(a) * g_radius), g_cy - (int)(cos(a) * g_radius),
             g_cx + (int)(sin(a) * (g_radius - len)), g_cy - (int)(cos(a) * (g_radius - len)));
    }

    /* anéis de distância */
    ring = CreatePen(PS_SOLID, 1, C_RING);
    SelectObject(mem, ring);
    SelectObject(mem, hollow);
    for (i = 1; i <= 4; i++) {
        int r = g_radius * i / 4;
        Ellipse(mem, g_cx - r, g_cy - r, g_cx + r + 1, g_cy + r + 1);
        sprintf(buf, "%d km", range * i / 4);
        text_xy(mem, g_small, C_RINGTXT, g_cx + (int)(r * 0.7071) + 3, g_cy - (int)(r * 0.7071) - 12, buf);
    }
    SelectObject(mem, oldpen);

    /* pontos cardeais */
    SetRect(&tr, g_cx - 20, g_cy - g_radius - 16, g_cx + 20, g_cy - g_radius);
    text_at(mem, g_bold, C_RINGTXT, &tr, "N", DT_CENTER | DT_SINGLELINE | DT_BOTTOM);
    SetRect(&tr, g_cx - 20, g_cy + g_radius + 1, g_cx + 20, g_cy + g_radius + 17);
    text_at(mem, g_bold, C_RINGTXT, &tr, "S", DT_CENTER | DT_SINGLELINE | DT_TOP);
    SetRect(&tr, g_cx + g_radius + 2, g_cy - 8, g_cx + g_radius + 18, g_cy + 8);
    text_at(mem, g_bold, C_RINGTXT, &tr, "L", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SetRect(&tr, g_cx - g_radius - 18, g_cy - 8, g_cx - g_radius - 2, g_cy + 8);
    text_at(mem, g_bold, C_RINGTXT, &tr, "O", DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    /* recorta no círculo: nada fora do alcance */
    {
        HRGN clip = CreateEllipticRgn(g_cx - g_radius, g_cy - g_radius, g_cx + g_radius + 1, g_cy + g_radius + 1);
        SelectClipRgn(mem, clip);
        DeleteObject(clip);
    }

    /* cidades de referência */
    if (g_places_on) {
        HBRUSH dot = CreateSolidBrush(C_PLACE);
        HGDIOBJ ob = SelectObject(mem, dot), op = SelectObject(mem, GetStockObject(NULL_PEN));
        for (i = 0; i < g_nplaces; i++) {
            project(g_place[i].lat, g_place[i].lon, &x, &y);
            if ((x - g_cx) * (x - g_cx) + (y - g_cy) * (y - g_cy) > g_radius * g_radius) continue;
            Rectangle(mem, x - 2, y - 2, x + 3, y + 3);
            text_xy(mem, g_small, C_PLACE, x + 5, y - 6, g_place[i].name);
        }
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(dot);
    }

    /* rastros */
    if (g_trails) {
        for (i = 0; i < g_nplanes; i++) {
            PLANE *p = &g_planes[i];
            int j, sx, sy;
            if (p->ntrail < 2 || !p->has_pos) continue;
            trailpen = CreatePen(PS_SOLID, 1, mix(alt_color(p->alt), C_SCOPE2, 45));
            oldpen = SelectObject(mem, trailpen);
            project(p->tlat[0], p->tlon[0], &sx, &sy);
            MoveToEx(mem, sx, sy, NULL);
            for (j = 1; j < p->ntrail; j++) {
                project(p->tlat[j], p->tlon[j], &sx, &sy);
                LineTo(mem, sx, sy);
            }
            project(p->lat, p->lon, &sx, &sy);
            LineTo(mem, sx, sy);
            SelectObject(mem, oldpen);
            DeleteObject(trailpen);
        }
    }

    /* aviões: primeiro os normais, o selecionado por último (por cima) */
    nlabels = 0;
    for (k = 0; k < 2; k++) {
        for (i = 0; i < g_nplanes; i++) {
            PLANE *p = &g_planes[i];
            int is_sel = g_sel[0] && !strcmp(p->hex, g_sel);
            COLORREF col;
            if (!p->has_pos || !g_have_rx || is_sel != k) continue;
            project(p->lat, p->lon, &x, &y);
            col = is_emergency(p) ? C_RED : alt_color(p->alt);
            if (is_sel) {
                HPEN sp = CreatePen(PS_SOLID, 1, C_SELECT);
                oldpen = SelectObject(mem, sp);
                SelectObject(mem, hollow);
                Ellipse(mem, x - 13, y - 13, x + 14, y + 14);
                SelectObject(mem, oldpen);
                DeleteObject(sp);
                sel = p;
            }
            draw_plane_icon(mem, x, y, p->track, is_sel ? C_SELECT : col, is_sel ? RGB(0x40, 0x30, 0) : mix(col, RGB(0, 0, 0), 55));
            if (is_sel || (g_labels && label_free(x + 10, y - 11, plane_name(p)))) {
                COLORREF tc = is_sel ? C_SELECT : mix(col, RGB(255, 255, 255), 35);
                text_xy(mem, g_small, tc, x + 10, y - 11, plane_name(p));
                if (p->alt == ALT_GROUND) strcpy(buf, "solo");
                else if (p->alt != NO_VALUE) sprintf(buf, "FL%03d", (p->alt + 50) / 100);
                else buf[0] = '\0';
                text_xy(mem, g_small, mix(tc, C_SCOPE2, 25), x + 10, y - 1, buf);
            }
        }
    }

    /* casa: o receptor no centro */
    SelectClipRgn(mem, NULL);
    {
        HPEN hp = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
        HBRUSH hb = CreateSolidBrush(RGB(0xE8, 0x55, 0x3C));
        HGDIOBJ ob = SelectObject(mem, hb), op = SelectObject(mem, hp);
        POINT house[5];
        house[0].x = g_cx;     house[0].y = g_cy - 6;
        house[1].x = g_cx + 5; house[1].y = g_cy - 1;
        house[2].x = g_cx + 4; house[2].y = g_cy + 5;
        house[3].x = g_cx - 4; house[3].y = g_cy + 5;
        house[4].x = g_cx - 5; house[4].y = g_cy - 1;
        Polygon(mem, house, 5);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(hb);
        DeleteObject(hp);
    }

    /* textos nos cantos */
    sprintf(buf, "Alcance %d km", range);
    text_xy(mem, g_bold, C_RINGTXT, 10, 8, buf);
    sprintf(buf, "%d aeronaves", g_nplanes);
    text_xy(mem, g_font, C_RING, 10, 24, buf);
    if (sel) {
        sprintf(buf, "%s", plane_name(sel));
        SetRect(&tr, w - 210, 8, w - 10, 24);
        text_at(mem, g_bold, C_SELECT, &tr, buf, DT_RIGHT | DT_SINGLELINE);
        if (sel->dist >= 0) {
            sprintf(buf, "%.0f km  %03.0f°", sel->dist, sel->brg);
            SetRect(&tr, w - 210, 24, w - 10, 40);
            text_at(mem, g_font, C_SELECT, &tr, buf, DT_RIGHT | DT_SINGLELINE);
        }
    }

    /* legenda de altitude */
    {
        int lx = 10, ly = h - 30, lw = 150, j;
        for (j = 0; j < lw; j++) {
            HPEN p = CreatePen(PS_SOLID, 1, alt_color(j * 42000 / lw));
            oldpen = SelectObject(mem, p);
            line(mem, lx + j, ly, lx + j, ly + 6);
            SelectObject(mem, oldpen);
            DeleteObject(p);
        }
        text_xy(mem, g_small, C_RINGTXT, lx, ly + 8, "0");
        text_xy(mem, g_small, C_RINGTXT, lx + lw * 10 / 42 - 6, ly + 8, "10k");
        text_xy(mem, g_small, C_RINGTXT, lx + lw * 20 / 42 - 6, ly + 8, "20k");
        text_xy(mem, g_small, C_RINGTXT, lx + lw * 30 / 42 - 6, ly + 8, "30k");
        text_xy(mem, g_small, C_RINGTXT, lx + lw * 40 / 42 - 12, ly + 8, "40k ft");
    }

    /* faixa de aviso */
    SetRectEmpty(&g_alert_rc);
    SetRectEmpty(&g_alert_close);
    while (g_alerts && g_nqueue > 0 && !find_plane(g_queue[0])) {      /* saiu do alcance: próximo */
        memmove(g_queue[0], g_queue[1], (size_t)(MAX_QUEUE - 1) * sizeof(g_queue[0]));
        g_nqueue--;
        g_alert_since = GetTickCount();
    }
    if (g_alerts && g_nqueue > 0) {
        PLANE *p = find_plane(g_queue[0]);
        int emerg = is_emergency(p), bw = w - 40 < 400 ? w - 40 : 400, bx = (w - bw) / 2, by = 46;
        COLORREF fill = emerg ? C_RED : RGB(0xE0, 0x9A, 0x20);
        char line2[96];
        SetRect(&g_alert_rc, bx, by, bx + bw, by + 42);
        round_box(mem, g_alert_rc.left, g_alert_rc.top, g_alert_rc.right, g_alert_rc.bottom, 8, fill,
                  mix(fill, RGB(0, 0, 0), 35));
        if (emerg) sprintf(buf, "EMERGÊNCIA %s  ·  %s", p->emerg[0] ? p->emerg : p->squawk, plane_name(p));
        else sprintf(buf, "Avião raro  ·  %s", plane_name(p));
        SetRect(&tr, bx + 10, by + 4, bx + bw - 60, by + 20);
        text_at(mem, g_bold, RGB(255, 255, 255), &tr, buf, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        line2[0] = '\0';
        if (!emerg) sprintf(line2, "%.20s  ·  ", p->rare);
        copyz(line2 + strlen(line2), p->desc[0] ? p->desc : p->type, 40);
        if (p->dist >= 0) sprintf(line2 + strlen(line2), "%s%.0f km a %03.0f°", line2[0] ? "  ·  " : "", p->dist, p->brg);
        strcat(line2, "  ·  clique para ver");
        SetRect(&tr, bx + 10, by + 21, bx + bw - 30, by + 38);
        text_at(mem, g_font, RGB(255, 255, 255), &tr, line2, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (g_nqueue > 1) {
            sprintf(buf, "+%d", g_nqueue - 1);
            SetRect(&tr, bx + bw - 64, by + 4, bx + bw - 28, by + 20);
            text_at(mem, g_bold, RGB(255, 255, 255), &tr, buf, DT_RIGHT | DT_SINGLELINE);
        }
        SetRect(&g_alert_close, bx + bw - 24, by + 4, bx + bw - 6, by + 22);
        text_at(mem, g_bold, RGB(255, 255, 255), &g_alert_close, "×", DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    /* botões de zoom */
    SetRect(&g_btn_in, w - 36, h - 64, w - 10, h - 38);
    SetRect(&g_btn_out, w - 36, h - 34, w - 10, h - 8);
    draw_button(mem, &g_btn_in, "+");
    draw_button(mem, &g_btn_out, "–");

    DeleteObject(ring);
    DeleteObject(grid);
    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldbmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static void zoom(int delta)
{
    int idx = g_range_idx + delta;
    if (idx < 0) idx = 0;
    if (idx >= NRANGES) idx = NRANGES - 1;
    if (idx == g_range_idx) return;
    g_range_idx = idx;
    invalidate_panels();
}

static void scope_click(int mx, int my)
{
    POINT pt;
    int i, best = -1, best_d = 15 * 15;
    pt.x = mx;
    pt.y = my;
    if (PtInRect(&g_alert_close, pt)) { alert_pop(); return; }
    if (PtInRect(&g_alert_rc, pt)) {
        char hex[8];
        copyz(hex, g_queue[0], sizeof(hex));
        alert_pop();
        select_plane(hex);
        return;
    }
    if (PtInRect(&g_btn_in, pt)) { zoom(-1); return; }
    if (PtInRect(&g_btn_out, pt)) { zoom(1); return; }
    for (i = 0; i < g_nplanes; i++) {
        int x, y, d;
        if (!g_planes[i].has_pos) continue;
        project(g_planes[i].lat, g_planes[i].lon, &x, &y);
        d = (x - mx) * (x - mx) + (y - my) * (y - my);
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    select_plane(best >= 0 ? g_planes[best].hex : "");
}

static LRESULT CALLBACK scope_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        paint_scope(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        scope_click((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_LBUTTONDBLCLK:
        scope_click((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case 0x020A: /* WM_MOUSEWHEEL */
        zoom((short)HIWORD(wp) > 0 ? -1 : 1);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ lista */

static void col_rect(int width, int col, int *l, int *r)
{
    int i, x = 0, fixed = 0;
    for (i = 1; i < NCOLS; i++) fixed += g_col_w[i];
    for (i = 0; i < col; i++) x += i == 0 ? width - fixed : g_col_w[i];
    *l = x;
    *r = x + (col == 0 ? width - fixed : g_col_w[col]);
}

static void draw_row(const DRAWITEMSTRUCT *di)
{
    HDC dc = di->hDC;
    RECT rc = di->rcItem, cell;
    int idx = (int)di->itemData, w = rc.right - rc.left, c, l, r;
    int selected = (di->itemState & ODS_SELECTED) != 0;
    PLANE *p;
    char buf[32];
    COLORREF bg, fg, muted;
    if ((int)di->itemID < 0 || idx < 0 || idx >= g_nplanes) {
        fill_rect(dc, rc.left, rc.top, rc.right, rc.bottom, RGB(255, 255, 255));
        return;
    }
    p = &g_planes[idx];
    bg = selected ? C_ROWSEL : (di->itemID % 2) ? C_ROWALT : RGB(255, 255, 255);
    fg = selected ? RGB(255, 255, 255) : is_emergency(p) ? C_RED : C_TEXT;
    muted = selected ? RGB(0xD8, 0xE6, 0xF4) : C_MUTED;
    fill_rect(dc, rc.left, rc.top, rc.right, rc.bottom, bg);
    for (c = 0; c < NCOLS; c++) {
        UINT align = DT_RIGHT;
        COLORREF col = fg;
        HFONT font = g_font;
        col_rect(w, c, &l, &r);
        SetRect(&cell, rc.left + l + 6, rc.top, rc.left + r - 6, rc.bottom);
        buf[0] = '\0';
        switch (c) {
        case COL_FLIGHT:
            fill_rect(dc, cell.left, rc.top + 5, cell.left + 8, rc.top + 13, is_emergency(p) ? C_RED : alt_color(p->alt));
            cell.left += 13;
            copyz(buf, plane_name(p), sizeof(buf));
            if (!p->has_pos) col = muted;
            font = g_bold;
            align = DT_LEFT;
            break;
        case COL_TYPE:
            copyz(buf, p->type, sizeof(buf));
            col = muted;
            align = DT_LEFT;
            break;
        case COL_ALT:
            if (p->alt == ALT_GROUND) strcpy(buf, "solo");
            else if (p->alt != NO_VALUE) thousands(buf, p->alt);
            break;
        case COL_GS:
            if (p->gs != NO_VALUE) sprintf(buf, "%d", p->gs);
            break;
        case COL_DIST:
            if (p->dist >= 0) sprintf(buf, "%.0f", p->dist);
            break;
        case COL_SQK:
            copyz(buf, p->squawk, sizeof(buf));
            break;
        }
        text_at(dc, font, col, &cell, buf, align | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}

static void list_selected(void)
{
    int i = (int)SendMessage(g_list, LB_GETCURSEL, 0, 0);
    if (g_suppress_sel || i < 0 || i >= g_nplanes) return;
    copyz(g_sel, g_planes[g_order[i]].hex, sizeof(g_sel));
    photo_want();
    invalidate_panels();
}

/* ------------------------------------------------------------------ painel */

static void detail_pair(HDC dc, int x, int y, int w, const char *label, const char *value)
{
    RECT r;
    SetRect(&r, x, y, x + 64, y + 16);
    text_at(dc, g_font, C_MUTED, &r, label, DT_LEFT | DT_SINGLELINE);
    SetRect(&r, x + 64, y, x + w - 4, y + 16);
    text_at(dc, g_bold, C_TEXT, &r, value[0] ? value : "—", DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
}

static void paint_photo(HDC dc, int x, int y, int r)
{
    RECT rc;
    const char *msg = NULL;
    fill_rect(dc, x, y, x + PHOTO_W + 2, y + PHOTO_H + 2, C_LINE);
    if (g_photo_state == PH_OK) {
        LONG w = g_photo_bmi->bmiHeader.biWidth, h = g_photo_bmi->bmiHeader.biHeight;
        if (h < 0) h = -h;
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, x + 1, y + 1, PHOTO_W, PHOTO_H, 0, 0, w, h, g_photo_bits, g_photo_bmi,
                      DIB_RGB_COLORS, SRCCOPY);
    } else {
        fill_rect(dc, x + 1, y + 1, x + PHOTO_W + 1, y + PHOTO_H + 1, RGB(0xE9, 0xEE, 0xF4));
        SetRect(&rc, x + 10, y + PHOTO_H / 2 - 14, x + PHOTO_W - 8, y + PHOTO_H);
        text_at(dc, g_font, C_MUTED, &rc,
                g_photo_state == PH_LOADING ? "Buscando foto..." :
                g_photo_state == PH_NOTHING ? "Sem foto desta aeronave" :
                g_photo_state == PH_LATER ? "Foto indisponível agora" : "Não deu para baixar a foto",
                DT_CENTER | DT_WORDBREAK);
    }
    x += PHOTO_W + 14;
    SetRect(&rc, x, y + 2, r, y + 18);
    text_at(dc, g_font, C_MUTED, &rc, "Foto", DT_LEFT | DT_SINGLELINE);
    if (g_photo_state == PH_OK) {
        SetRect(&rc, x, y + 18, r, y + 50);
        text_at(dc, g_bold, C_TEXT, &rc, g_photo_by[0] ? g_photo_by : "autor não informado", DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);
        msg = "planespotters.net";
    } else if (g_photo_state == PH_NOTHING) msg = "Ninguém publicou uma foto dela no planespotters.net.";
    else if (g_photo_state == PH_LATER) msg = "O limite de pedidos ao planespotters.net chegou; tente mais tarde.";
    else if (g_photo_state == PH_ERROR) msg = "O gateway não respondeu à foto.";
    if (msg) {
        SetRect(&rc, x, g_photo_state == PH_OK ? y + 50 : y + 18, r, y + PHOTO_H);
        text_at(dc, g_font, g_photo_state == PH_OK ? C_NAVY2 : C_MUTED, &rc, msg, DT_LEFT | DT_WORDBREAK);
    }
}

static void paint_details(HDC dc, int l, int t, int r, int b)
{
    PLANE *p = g_sel[0] ? find_plane(g_sel) : NULL;
    RECT rc;
    char a[64], c2[64];
    int x = l + 14, y = t + 10, half = (r - l - 28) / 2;
    fill_rect(dc, l, t, r, b, C_PANEL);
    fill_rect(dc, l, t, r, t + 1, C_LINE);
    if (!p) {
        SetRect(&rc, l + 30, t + (b - t) / 2 - 16, r - 30, b);
        text_at(dc, g_font, C_MUTED, &rc,
                g_sel[0] ? "A aeronave selecionada saiu do alcance do receptor."
                         : "Clique num avião no radar ou na lista para ver os detalhes.",
                DT_CENTER | DT_WORDBREAK);
        return;
    }
    /* cabeçalho: nome grande + pílula de altitude */
    round_box(dc, x, y + 2, x + 6, y + 26, 4, is_emergency(p) ? C_RED : alt_color(p->alt), is_emergency(p) ? C_RED : alt_color(p->alt));
    SetRect(&rc, x + 14, y, r - 120, y + 20);
    text_at(dc, g_title, C_TEXT, &rc, plane_name(p), DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    a[0] = '\0';
    if (p->desc[0]) copyz(a, p->desc, sizeof(a));
    else if (p->type[0]) copyz(a, p->type, sizeof(a));
    SetRect(&rc, x + 14, y + 20, r - 14, y + 34);
    text_at(dc, g_font, C_MUTED, &rc, a[0] ? a : "Tipo desconhecido", DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (is_emergency(p)) {
        sprintf(a, "EMERGÊNCIA %s", p->emerg[0] ? p->emerg : p->squawk);
        SetRect(&rc, r - 200, y + 2, r - 14, y + 18);
        text_at(dc, g_bold, C_RED, &rc, a, DT_RIGHT | DT_SINGLELINE);
    } else if (p->alt != NO_VALUE) {
        RECT pill;
        if (p->alt == ALT_GROUND) strcpy(a, "no solo");
        else {
            thousands(c2, p->alt);
            sprintf(a, "%s ft", c2);
        }
        SetRect(&pill, r - 110, y + 1, r - 14, y + 19);
        round_box(dc, pill.left, pill.top, pill.right, pill.bottom, 14, alt_color(p->alt), mix(alt_color(p->alt), RGB(0, 0, 0), 25));
        text_at(dc, g_bold, RGB(0x10, 0x10, 0x10), &pill, a, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    y += 42;
    if (p->op[0] || p->country[0] || p->rare[0]) {
        if (p->op[0] && p->country[0]) sprintf(a, "%.30s  ·  %.24s", p->op, p->country);
        else copyz(a, p->op[0] ? p->op : p->country, sizeof(a));
        if (p->rare[0]) sprintf(a + strlen(a), "%s%s", a[0] ? "  ·  " : "", p->rare);
        SetRect(&rc, x, y - 6, r - 14, y + 8);
        text_at(dc, g_font, C_NAVY2, &rc, a, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        y += 14;
    }
    fill_rect(dc, x, y, r - 14, y + 1, C_LINE);
    y += 8;

    detail_pair(dc, x, y, half, "Matrícula", p->reg);
    strcpy(a, p->hex);
    CharUpper(a);
    detail_pair(dc, x + half, y, half, "Hex ICAO", a);
    y += 18;
    a[0] = '\0';
    if (p->gs != NO_VALUE) sprintf(a, "%d kt · %d km/h", p->gs, (int)(p->gs * 1.852 + 0.5));
    detail_pair(dc, x, y, half, "Velocidade", a);
    a[0] = '\0';
    if (p->track != NO_VALUE) sprintf(a, "%03d°", p->track);
    detail_pair(dc, x + half, y, half, "Rumo", a);
    y += 18;
    a[0] = '\0';
    if (p->rate != NO_VALUE) {
        thousands(c2, p->rate < 0 ? -p->rate : p->rate);
        sprintf(a, "%s%s ft/min", p->rate > 0 ? "• sobe " : p->rate < 0 ? "• desce " : "", c2);
        if (p->rate > -64 && p->rate < 64) strcpy(a, "nivelado");
    }
    detail_pair(dc, x, y, half, "Vertical", a);
    detail_pair(dc, x + half, y, half, "Squawk", p->squawk);
    y += 18;
    a[0] = '\0';
    if (p->dist >= 0) sprintf(a, "%.0f km a %03.0f°", p->dist, p->brg);
    detail_pair(dc, x, y, half, "Distância", a);
    detail_pair(dc, x + half, y, half, "Categoria", p->cat);
    y += 18;
    a[0] = '\0';
    if (p->has_pos) sprintf(a, "%.3f, %.3f", p->lat, p->lon);
    detail_pair(dc, x, y, half, "Posição", a);
    a[0] = '\0';
    if (p->rssi != 0) sprintf(a, "%.1f dBFS", p->rssi);
    detail_pair(dc, x + half, y, half, "Sinal", a);
    y += 18;
    a[0] = '\0';
    if (p->seen != NO_VALUE) sprintf(a, p->seen < 2 ? "agora" : "há %d s", p->seen);
    detail_pair(dc, x, y, half, "Visto", a);
    paint_photo(dc, x, b - PHOTO_H - 14, r - 14);     /* sempre no mesmo lugar, com ou sem companhia */
}

/* triângulo de ordenação: para baixo = decrescente */
static void sort_arrow(HDC dc, int x, int y, int desc)
{
    POINT t[3];
    HBRUSH br = CreateSolidBrush(C_NAVY2);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, GetStockObject(NULL_PEN));
    t[0].x = x;     t[0].y = desc ? y - 2 : y + 3;
    t[1].x = x + 7; t[1].y = t[0].y;
    t[2].x = x + 3; t[2].y = desc ? y + 3 : y - 2;
    if (!desc) t[2].x = x + 3;
    Polygon(dc, t, 3);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
}

static void paint_main(HWND hwnd)
{
    PAINTSTRUCT ps;
    RECT rc, tr;
    HDC dc = BeginPaint(hwnd, &ps), mem;
    HBITMAP bmp;
    HGDIOBJ old;
    int w, h, px, c, l, r, list_w;
    char buf[200];

    GetClientRect(hwnd, &rc);
    w = rc.right;
    h = rc.bottom;
    mem = CreateCompatibleDC(dc);
    bmp = CreateCompatibleBitmap(dc, w, h);
    old = SelectObject(mem, bmp);
    px = g_scope_size;

    /* faixa do título */
    fill_rect(mem, 0, 0, w, TOP_H, C_NAVY);
    fill_rect(mem, 0, TOP_H - 2, w, TOP_H, C_NAVY2);
    DrawIconEx(mem, 10, 6, g_icon, 32, 32, 0, NULL, DI_NORMAL);
    text_xy(mem, g_title, RGB(255, 255, 255), 50, 6, APP_NAME);
    if (g_have_rx)
        sprintf(buf, "Tráfego aéreo ao vivo  ·  atualiza a cada %d s", g_refresh);
    else
        sprintf(buf, "Gateway %s:%d", g_host, g_port);
    text_xy(mem, g_font, RGB(0xA9, 0xC4, 0xDE), 50, 25, buf);
    if (g_nplanes || g_unique) {
        int bx = w - 14;
        if (g_unique) {
            sprintf(buf, "%d", g_unique);
            SetRect(&tr, bx - 90, 5, bx, 25);
            text_at(mem, g_title, RGB(255, 255, 255), &tr, buf, DT_RIGHT | DT_SINGLELINE);
            SetRect(&tr, bx - 90, 25, bx, 41);
            text_at(mem, g_font, RGB(0xA9, 0xC4, 0xDE), &tr, "únicas hoje", DT_RIGHT | DT_SINGLELINE);
            bx -= 100;
        }
        sprintf(buf, "%d", g_nplanes);
        SetRect(&tr, bx - 90, 5, bx, 25);
        text_at(mem, g_title, RGB(255, 255, 255), &tr, buf, DT_RIGHT | DT_SINGLELINE);
        SetRect(&tr, bx - 90, 25, bx, 41);
        text_at(mem, g_font, RGB(0xA9, 0xC4, 0xDE), &tr, "no ar agora", DT_RIGHT | DT_SINGLELINE);
    }

    /* cabeçalho da lista */
    list_w = w - px;
    {
        RECT lr;
        GetClientRect(g_list, &lr);
        list_w = lr.right;
    }
    fill_rect(mem, px, TOP_H, w, TOP_H + HEAD_H, RGB(0xE9, 0xEE, 0xF4));
    fill_rect(mem, px, TOP_H + HEAD_H - 1, w, TOP_H + HEAD_H, C_LINE);
    for (c = 0; c < NCOLS; c++) {
        col_rect(list_w, c, &l, &r);
        SetRect(&tr, px + l + 6, TOP_H, px + r - 6, TOP_H + HEAD_H);
        if (c == COL_FLIGHT) tr.left += 13;
        strcpy(buf, g_col_title[c]);
        text_at(mem, c == g_sort ? g_bold : g_font, c == g_sort ? C_NAVY2 : C_MUTED, &tr, buf,
                (c == COL_FLIGHT || c == COL_TYPE ? DT_LEFT : DT_RIGHT) | DT_VCENTER | DT_SINGLELINE);
        if (c == g_sort) {
            SIZE sz;
            HGDIOBJ of = SelectObject(mem, g_bold);
            GetTextExtentPoint32(mem, buf, (int)strlen(buf), &sz);
            SelectObject(mem, of);
            sort_arrow(mem, (c == COL_FLIGHT || c == COL_TYPE) ? tr.left + sz.cx + 4 : tr.right - sz.cx - 10,
                       TOP_H + HEAD_H / 2, g_sort_desc);
        }
        if (c > 0) fill_rect(mem, px + l, TOP_H + 4, px + l + 1, TOP_H + HEAD_H - 4, C_LINE);
    }
    fill_rect(mem, px, TOP_H, px + 1, h - STATUS_H, C_LINE);

    /* detalhes */
    paint_details(mem, px, h - STATUS_H - DETAIL_H, w, h - STATUS_H);

    /* barra de estado */
    fill_rect(mem, 0, h - STATUS_H, w, h, RGB(0xE4, 0xE8, 0xEE));
    fill_rect(mem, 0, h - STATUS_H, w, h - STATUS_H + 1, C_LINE);
    if (g_status[0]) strcpy(buf, g_status);
    else {
        sprintf(buf, "%d aeronaves", g_nplanes);
        if (g_maxrange) sprintf(buf + strlen(buf), "  ·  alcance máximo hoje %d km", (int)(g_maxrange * 1.852 + 0.5));
        sprintf(buf + strlen(buf), "  ·  atualizado às %s", g_updated);
    }
    SetRect(&tr, 10, h - STATUS_H, w - 240, h);
    {
        RECT dot;
        SetRect(&dot, tr.left, h - STATUS_H + 7, tr.left + 8, h - STATUS_H + 15);
        round_box(mem, dot.left, dot.top, dot.right, dot.bottom, 8,
                  g_error == 1 ? C_RED : g_error ? RGB(0xE0, 0x9A, 0x20) : g_updated[0] ? RGB(0x2E, 0xB0, 0x5C) : C_MUTED,
                  RGB(0x80, 0x80, 0x80));
        tr.left += 14;
    }
    text_at(mem, g_font, C_TEXT, &tr, buf, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    sprintf(buf, "%s:%d", g_host, g_port);
    SetRect(&tr, w - 230, h - STATUS_H, w - 10, h);
    text_at(mem, g_font, C_MUTED, &tr, buf, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static void layout(int w, int h)
{
    int avail_h = h - TOP_H - STATUS_H;
    g_scope_size = w - PANEL_W;
    if (g_scope_size > avail_h + 120) g_scope_size = avail_h + 120;
    if (g_scope_size < 200) g_scope_size = 200;
    MoveWindow(g_scope, 0, TOP_H, g_scope_size, avail_h, TRUE);
    MoveWindow(g_list, g_scope_size + 1, TOP_H + HEAD_H, w - g_scope_size - 1,
               avail_h - HEAD_H - DETAIL_H, TRUE);
    InvalidateRect(g_main, NULL, FALSE);
}

/* ------------------------------------------------------------------ menu e janela */

static void set_check(int cmd, int on)
{
    CheckMenuItem(GetMenu(g_main), (UINT)cmd, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
}

static HMENU make_menu(void)
{
    HMENU bar = CreateMenu(), file = CreatePopupMenu(), view = CreatePopupMenu(), help = CreatePopupMenu();
    AppendMenu(file, MF_STRING, CMD_REFRESH, "&Atualizar agora\tF5");
    AppendMenu(file, MF_SEPARATOR, 0, NULL);
    AppendMenu(file, MF_STRING, CMD_EXIT, "&Sair\tAlt+F4");
    AppendMenu(view, MF_STRING, CMD_ZOOMIN, "&Aproximar\t+");
    AppendMenu(view, MF_STRING, CMD_ZOOMOUT, "A&fastar\t-");
    AppendMenu(view, MF_SEPARATOR, 0, NULL);
    AppendMenu(view, MF_STRING, CMD_TRAILS, "&Rastros\tR");
    AppendMenu(view, MF_STRING, CMD_LABELS, "Ró&tulos dos voos\tT");
    AppendMenu(view, MF_STRING, CMD_PLACES, "&Cidades\tC");
    AppendMenu(view, MF_STRING, CMD_ALERTS, "A&visos de emergência e raros\tV");
    AppendMenu(view, MF_SEPARATOR, 0, NULL);
    AppendMenu(view, MF_STRING, CMD_DESELECT, "&Limpar seleção\tEsc");
    AppendMenu(help, MF_STRING, CMD_ABOUT, "&Sobre o Radar 98...");
    AppendMenu(bar, MF_POPUP, (UINT)file, "&Arquivo");
    AppendMenu(bar, MF_POPUP, (UINT)view, "&Exibir");
    AppendMenu(bar, MF_POPUP, (UINT)help, "A&juda");
    return bar;
}

static HACCEL make_accels(void)
{
    ACCEL a[14];
    int n = 0;
    a[n].fVirt = FVIRTKEY; a[n].key = VK_F5; a[n++].cmd = CMD_REFRESH;
    a[n].fVirt = FVIRTKEY; a[n].key = VK_ADD; a[n++].cmd = CMD_ZOOMIN;
    a[n].fVirt = FVIRTKEY; a[n].key = 0xBB; a[n++].cmd = CMD_ZOOMIN;        /* tecla = / + */
    a[n].fVirt = FVIRTKEY | FSHIFT; a[n].key = 0xBB; a[n++].cmd = CMD_ZOOMIN;
    a[n].fVirt = FVIRTKEY; a[n].key = VK_SUBTRACT; a[n++].cmd = CMD_ZOOMOUT;
    a[n].fVirt = FVIRTKEY; a[n].key = 0xBD; a[n++].cmd = CMD_ZOOMOUT;       /* tecla - */
    a[n].fVirt = FVIRTKEY; a[n].key = 'R'; a[n++].cmd = CMD_TRAILS;
    a[n].fVirt = FVIRTKEY; a[n].key = 'T'; a[n++].cmd = CMD_LABELS;
    a[n].fVirt = FVIRTKEY; a[n].key = 'C'; a[n++].cmd = CMD_PLACES;
    a[n].fVirt = FVIRTKEY; a[n].key = 'V'; a[n++].cmd = CMD_ALERTS;
    a[n].fVirt = FVIRTKEY; a[n].key = VK_ESCAPE; a[n++].cmd = CMD_DESELECT;
    return CreateAcceleratorTable(a, n);
}

static void about(void)
{
    MSGBOXPARAMS mb;
    memset(&mb, 0, sizeof(mb));
    mb.cbSize = sizeof(mb);
    mb.hwndOwner = g_main;
    mb.hInstance = g_inst;
    mb.lpszCaption = "Sobre o Radar 98";
    mb.lpszText = APP_NAME " versão " APP_VERSION "\r\n\r\n"
                  "Radar de aviões ADS-B para Windows 95, 98 e ME.\r\n"
                  "Dados do receptor de Franca/SP: radar.meulab.fun\r\n"
                  "(tar1090) e adsb.meulab.fun, pelo gateway radar98.py.\r\n"
                  "Fotos das aeronaves: planespotters.net (os direitos\r\n"
                  "são dos fotógrafos, cujo nome aparece com a foto).\r\n\r\n"
                  "Avisa (som e faixa no radar) quando aparece um avião\r\n"
                  "em emergência (7500, 7600, 7700) ou raro; V liga/desliga.\r\n\r\n"
                  "Feito com Open Watcom C.\r\n\r\n"
                  "© Copyright Eliel9012 2026";
    mb.dwStyle = MB_OK | MB_USERICON;
    mb.lpszIcon = MAKEINTRESOURCE(1);
    MessageBoxIndirect(&mb);
}

static void save_config(void)
{
    char v[16];
    RECT rc;
    if (!IsIconic(g_main) && !IsZoomed(g_main) && GetWindowRect(g_main, &rc)) {
        g_win_w = rc.right - rc.left;
        g_win_h = rc.bottom - rc.top;
    }
#define PUT(key, val) (sprintf(v, "%d", (val)), WritePrivateProfileString("Radar98", key, v, g_ini))
    PUT("Range", g_ranges[g_range_idx]);
    PUT("Trails", g_trails);
    PUT("Places", g_places_on);
    PUT("Labels", g_labels);
    PUT("Alerts", g_alerts);
    PUT("Sort", g_sort);
    PUT("SortDesc", g_sort_desc);
    PUT("Width", g_win_w);
    PUT("Height", g_win_h);
#undef PUT
}

static void read_config(void)
{
    char *slash;
    int i, range;
    GetModuleFileName(NULL, g_ini, sizeof(g_ini));
    slash = strrchr(g_ini, '\\');
    strcpy(slash ? slash + 1 : g_ini, "RADAR98.INI");
    GetPrivateProfileString("Radar98", "Host", g_host, g_host, sizeof(g_host), g_ini);
    g_port = GetPrivateProfileInt("Radar98", "Port", g_port, g_ini);
    g_refresh = GetPrivateProfileInt("Radar98", "Refresh", g_refresh, g_ini);
    if (g_refresh < 2) g_refresh = 2;
    range = GetPrivateProfileInt("Radar98", "Range", g_ranges[g_range_idx], g_ini);
    for (i = 0; i < NRANGES; i++)
        if (g_ranges[i] <= range) g_range_idx = i;
    g_trails = GetPrivateProfileInt("Radar98", "Trails", g_trails, g_ini);
    g_places_on = GetPrivateProfileInt("Radar98", "Places", g_places_on, g_ini);
    g_labels = GetPrivateProfileInt("Radar98", "Labels", g_labels, g_ini);
    g_alerts = GetPrivateProfileInt("Radar98", "Alerts", g_alerts, g_ini) != 0;
    g_sort = GetPrivateProfileInt("Radar98", "Sort", g_sort, g_ini);
    if (g_sort < 0 || g_sort >= NCOLS) g_sort = COL_DIST;
    g_sort_desc = GetPrivateProfileInt("Radar98", "SortDesc", 0, g_ini) != 0;
    g_win_w = GetPrivateProfileInt("Radar98", "Width", g_win_w, g_ini);
    g_win_h = GetPrivateProfileInt("Radar98", "Height", g_win_h, g_ini);
}

static void header_click(int mx, int my)
{
    int c, l, r;
    RECT lr;
    if (my < TOP_H || my >= TOP_H + HEAD_H || mx < g_scope_size) return;
    GetClientRect(g_list, &lr);
    for (c = 0; c < NCOLS; c++) {
        col_rect(lr.right, c, &l, &r);
        if (mx - g_scope_size >= l && mx - g_scope_size < r) {
            if (g_sort == c) g_sort_desc = !g_sort_desc;
            else {
                g_sort = c;
                g_sort_desc = (c == COL_ALT || c == COL_GS);
            }
            fill_list();
            ensure_visible();
            InvalidateRect(g_main, NULL, FALSE);
            return;
        }
    }
}

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_main = hwnd;
        g_scope = CreateWindowEx(0, "Radar98Scope", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10,
                                 hwnd, NULL, g_inst, NULL);
        g_list = CreateWindowEx(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP |
                                LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                0, 0, 10, 10, hwnd, (HMENU)ID_LIST, g_inst, NULL);
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) layout(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)lp)->ptMinTrackSize.x = 720;
        ((MINMAXINFO *)lp)->ptMinTrackSize.y = 600;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint_main(hwnd);
        return 0;
    case WM_LBUTTONDOWN:
        header_click((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT *)lp)->itemHeight = ROW_H;
        return TRUE;
    case WM_DRAWITEM:
        if (wp == ID_LIST) {
            draw_row((const DRAWITEMSTRUCT *)lp);
            return TRUE;
        }
        break;
    case WM_APP_DATA:
        on_data((char *)lp);
        return 0;
    case WM_APP_PHOTO:
        on_photo((PHOTO_REPLY *)lp);
        return 0;
    case WM_TIMER:
        if (wp == TIMER_PHOTO) photo_start();
        else if (wp == TIMER_ALERT) alert_tick();
        else if (wp == TIMER_FLASH) flash_tick();
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_LIST:
            if (HIWORD(wp) == LBN_SELCHANGE) list_selected();
            return 0;
        case CMD_REFRESH:
            SetEvent(g_wake);
            return 0;
        case CMD_EXIT:
            DestroyWindow(hwnd);
            return 0;
        case CMD_ZOOMIN:
            zoom(-1);
            return 0;
        case CMD_ZOOMOUT:
            zoom(1);
            return 0;
        case CMD_TRAILS:
            g_trails = !g_trails;
            set_check(CMD_TRAILS, g_trails);
            InvalidateRect(g_scope, NULL, FALSE);
            return 0;
        case CMD_LABELS:
            g_labels = !g_labels;
            set_check(CMD_LABELS, g_labels);
            InvalidateRect(g_scope, NULL, FALSE);
            return 0;
        case CMD_PLACES:
            g_places_on = !g_places_on;
            set_check(CMD_PLACES, g_places_on);
            InvalidateRect(g_scope, NULL, FALSE);
            return 0;
        case CMD_ALERTS:
            g_alerts = !g_alerts;
            set_check(CMD_ALERTS, g_alerts);
            if (!g_alerts) {
                g_nqueue = 0;
                KillTimer(hwnd, TIMER_ALERT);
            }
            InvalidateRect(g_scope, NULL, FALSE);
            return 0;
        case CMD_DESELECT:
            select_plane("");
            return 0;
        case CMD_ABOUT:
            about();
            return 0;
        }
        break;
    case WM_DESTROY:
        save_config();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* Janela inicial cabe na tela (o CF-27 tem 800x600): no maximo 90% da area util, centralizada.
 * Maximizar continua no botao da barra de titulo. */
static void fit_window(int *x, int *y, int *w, int *h)
{
    RECT wa;
    int aw, ah;

    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) {
        wa.left = wa.top = 0;
        wa.right = GetSystemMetrics(SM_CXSCREEN);
        wa.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    aw = wa.right - wa.left;
    ah = wa.bottom - wa.top;
    if (*w > aw * 9 / 10) *w = aw * 9 / 10;
    if (*h > ah * 9 / 10) *h = ah * 9 / 10;
    if (*w < 320) *w = 320;
    if (*h < 240) *h = 240;
    *x = wa.left + (aw - *w) / 2;
    *y = wa.top + (ah - *h) / 2;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    WSADATA wsa;
    MSG m;
    HACCEL accel;
    DWORD tid;
    int win_x, win_y;
    (void)prev;
    (void)cmd;

    g_inst = inst;
    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        MessageBox(NULL, "Não foi possível iniciar o Winsock.", APP_NAME, MB_ICONSTOP);
        return 1;
    }
    read_config();
    g_font = make_font(-11, FW_NORMAL, "MS Sans Serif");
    g_bold = make_font(-11, FW_BOLD, "MS Sans Serif");
    g_big = make_font(-13, FW_BOLD, "MS Sans Serif");
    g_title = make_font(-16, FW_BOLD, "MS Sans Serif");
    g_small = make_font(-9, FW_NORMAL, "Small Fonts");
    g_icon = LoadIcon(inst, MAKEINTRESOURCE(1));
    g_icon_small = (HICON)LoadImage(inst, MAKEINTRESOURCE(1), IMAGE_ICON, 16, 16, 0);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = scope_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_CROSS);
    wc.style = CS_DBLCLKS;
    wc.lpszClassName = "Radar98Scope";
    RegisterClass(&wc);
    wc.lpfnWndProc = main_proc;
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.style = 0;
    wc.lpszClassName = "Radar98Main";
    RegisterClass(&wc);

    fit_window(&win_x, &win_y, &g_win_w, &g_win_h);
    CreateWindowEx(0, "Radar98Main", APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                   win_x, win_y, g_win_w, g_win_h, NULL, make_menu(), inst, NULL);
    if (!g_main) return 1;
    SendMessage(g_main, WM_SETICON, ICON_SMALL, (LPARAM)g_icon_small);
    set_check(CMD_TRAILS, g_trails);
    set_check(CMD_LABELS, g_labels);
    set_check(CMD_PLACES, g_places_on);
    set_check(CMD_ALERTS, g_alerts);
    ShowWindow(g_main, show);
    UpdateWindow(g_main);
    SetFocus(g_scope);

    g_wake = CreateEvent(NULL, FALSE, FALSE, NULL);
    CreateThread(NULL, 0, poll_thread, NULL, 0, &tid);
    accel = make_accels();
    while (GetMessage(&m, NULL, 0, 0)) {
        if (!TranslateAccelerator(g_main, accel, &m)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
    }
    WSACleanup();
    return (int)m.wParam;
}
