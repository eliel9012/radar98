/*
 * Radar 98 - radar de aviões ADS-B para Windows 95/98/ME.
 * Lê o gateway radar98.py (HTTP/1.0, texto windows-1252 separado por TAB).
 * Compilar com Open Watcom: veja build.sh / BUILDOW.BAT; para Windows NT PowerPC, ntppc/build.sh.
 *
 * A aparência segue as enciclopédias multimídia de 1999: moldura preta, localizador à
 * esquerda, mapa de atlas e a aeronave escolhida como um artigo. Tudo é desenhado aqui
 * com a GDI; não há bitmap de terceiros.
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
#define APP_VERSION  "2.0"
#ifdef _M_PPC                                    /* ntppc/build.sh */
#define APP_SYSTEM   "Windows NT 4.0 PowerPC."
#define APP_COMPILER "Feito com GCC."
#else
#define APP_SYSTEM   "Windows 95, 98 e ME."
#define APP_COMPILER "Feito com Open Watcom C."
#endif
#define MAX_PLANES   400
#define MAX_PLACES   64
#define MAX_TRAIL    16
#define NO_VALUE     (-99999)
#define ALT_GROUND   (-1000)
#define WM_APP_DATA  (WM_APP + 1)
#define WM_APP_PHOTO (WM_APP + 2)
#define WM_WHEEL     0x020A          /* WM_MOUSEWHEEL, que o Windows 95 não define */
#define TIMER_PHOTO  1
#define TIMER_FLASH  2
#define TIMER_ALERT  3
#define TIMER_HOVER  4
#define TIMER_REPEAT 5
#define MAX_ALERTED  256
#define MAX_QUEUE    8
#define MAX_HISTORY  32
#define ALERT_SHOW   60000
#define PHOTO_W      180
#define PHOTO_H      120
#define PI           3.14159265358979

/* medidas da janela */
#define EDGE         4               /* borda preta, também serve para redimensionar */
#define CAP_H        20              /* barra de título */
#define NAV_H        28              /* barra de navegação */
#define FOOT_H       18              /* linha de estado */
#define INDEX_W      280             /* localizador */
#define INDEX_SLIM   22              /* localizador recolhido */
#define ART_W        208             /* coluna do artigo */
#define HEAD_H       62              /* título do artigo */
#define STRIP_H      20              /* faixa de título dos painéis */
#define COLHEAD_H    17
#define ROW_H        17
#define SB_W         15
#define NARROW_W     700             /* abaixo disso, localizador e artigo se revezam */

#define ID_FIND      101
#define ID_BUTTON    110             /* ID_BUTTON + índice em g_btn */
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
#define CMD_FIND     210
#define CMD_HOME     211
#define CMD_BACK     212
#define CMD_FORWARD  213
#define CMD_INDEX    214
#define CMD_ARTICLE  215
#define CMD_ALERTGO  216
#define CMD_RESET    217
#define CMD_MIN      218
#define CMD_MAX      219
#define CMD_SORT     230             /* + coluna */
#define CMD_FILTER   240             /* + filtro */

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

/* colunas da lista: título, largura (0 = o que sobrar) */
enum { COL_FLIGHT, COL_TYPE, COL_ALT, COL_GS, COL_DIST, COL_SQK, NCOLS };
static const char *g_col_title[NCOLS] = { "Voo", "Tipo", "Alt.", "Vel.", "Dist.", "Sqk" };
static const int g_col_w[NCOLS] = { 0, 34, 41, 29, 42, 34 };

enum { FILTER_ALL, FILTER_AIR, FILTER_GROUND, FILTER_SPECIAL, FILTER_RANGE, NFILTERS };
static const char *g_filter_name[NFILTERS] = {
    "Tudo", "Em voo", "No solo", "Emergências e raros", "Dentro do alcance do mapa"
};

/* botões desenhados pelo programa: são janelas filhas, então aceitam Tab, Espaço e Enter */
enum { BK_TEXT, BK_BACK, BK_FORWARD, BK_BOX, BK_COMBO, BK_TOGGLE, BK_MIN, BK_MAX, BK_CLOSE };
enum { B_HOME, B_BACK, B_FORWARD, B_FILE, B_VIEW, B_SORT, B_HELP, B_TOGGLE, B_FILTER, B_REFRESH, B_RESET,
       B_MIN, B_MAX, B_CLOSE, NBUTTONS };
typedef struct {
    int kind, cmd;                   /* cmd 0 = abre um menu */
    const char *text, *tip;
    HWND hwnd;
} BUTTON;
static BUTTON g_btn[NBUTTONS] = {
    { BK_TEXT,    CMD_HOME,    "&Início",      "Volta à página inicial.", NULL },
    { BK_BACK,    CMD_BACK,    "",             "Artigo anterior (Alt+Esquerda)", NULL },
    { BK_FORWARD, CMD_FORWARD, "",             "Próximo artigo (Alt+Direita)", NULL },
    { BK_TEXT,    0,           "&Arquivo",     NULL, NULL },
    { BK_TEXT,    0,           "&Exibir",      NULL, NULL },
    { BK_TEXT,    0,           "&Classificar", "Escolhe a ordem da lista.", NULL },
    { BK_TEXT,    0,           "A&juda",       NULL, NULL },
    { BK_TOGGLE,  CMD_INDEX,   "",             "Mostra ou recolhe o localizador (L)", NULL },
    { BK_COMBO,   0,           "",             "Escolhe o que aparece na lista.", NULL },
    { BK_BOX,     CMD_REFRESH, "Atualizar (F5)", "Busca os dados agora.", NULL },
    { BK_BOX,     CMD_RESET,   "Nova busca",   "Limpa o texto e o tipo da busca.", NULL },
    { BK_MIN,     CMD_MIN,     "",             "Minimizar", NULL },
    { BK_MAX,     CMD_MAX,     "",             "Maximizar ou restaurar", NULL },
    { BK_CLOSE,   CMD_EXIT,    "",             "Fechar", NULL }
};

/* barra de rolagem própria, no estilo da época */
typedef struct {
    RECT rc;
    int pos, page, total;            /* em linhas (lista) ou pixels (artigo) */
    int grab;                        /* arrastando: distância do mouse ao topo do botão; -1 = não */
    int step;                        /* repetição com o botão preso */
} SBAR;

static HINSTANCE g_inst;
static HWND g_main, g_scope, g_list, g_find, g_head, g_article, g_tip, g_about;
static HFONT g_font, g_bold, g_head_font, g_title, g_ghost, g_small, g_word;
static HICON g_icon, g_icon_small;
static HANDLE g_wake;
static HPALETTE g_pal = NULL;                  /* só em telas de 256 cores */
static char g_host[128] = "192.168.78.1";
static int g_port = 9871;
static int g_refresh = 5;
static int g_range_idx = 4;
static int g_trails = 1, g_places_on = 1, g_labels = 1;
static int g_index_on = 1, g_article_on = 1;
static int g_peek = 0;                         /* janela estreita: 1 = localizador à frente do artigo */
static int g_home = 1, g_home_asked = 0;       /* página inicial até chegar o primeiro dado */
static int g_home_sel = 0;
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
static int g_nrows = 0;                        /* linhas depois do filtro */
static int g_filter = FILTER_ALL;
static char g_query[40] = "";
static PLACE g_place[MAX_PLACES];
static int g_nplaces = 0;
static double g_lat0 = 0, g_lon0 = 0;          /* vem do gateway */
static int g_have_rx = 0;
static char g_sel[8] = "";
static char g_history[MAX_HISTORY][8];
static int g_nhistory = 0, g_hpos = -1;
static char g_status[200] = "Conectando ao gateway...";
static char g_updated[16] = "";
static int g_error = 0;
static int g_unique = 0, g_maxrange = 0;
static RECT g_btn_in, g_btn_out, g_head_close;
static SBAR g_list_sb, g_art_sb;
static int g_active = 1;
static HWND g_hover = NULL, g_tip_for = NULL;
static char g_tip_text[160] = "", g_tip_next[160] = "";
static DWORD g_tip_since = 0;
static HBITMAP g_base = NULL;                  /* mapa pronto, sem aviões: só refaz quando muda */
static int g_base_w = 0, g_base_h = 0, g_base_ok = 0;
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
static const double g_grat[] = { 0.05, 0.1, 0.25, 0.5, 1, 1, 2, 2 };       /* graus entre as linhas do mapa */
#define NRANGES ((int)(sizeof(g_ranges) / sizeof(g_ranges[0])))

static void layout(void);
static void select_plane(const char *hex, int from_list);
static void update_buttons(void);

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

/* PALETTERGB pede a cor mais próxima da paleta; em telas de 16 ou 24 bits é igual a RGB */
#define COL(r, g, b) PALETTERGB(r, g, b)
#define C_BLACK     COL(0x00, 0x00, 0x00)
#define C_WHITE     COL(0xFF, 0xFF, 0xFF)
#define C_LINE      COL(0x84, 0x84, 0x84)      /* fios da moldura */
#define C_CAPTION   COL(0xA0, 0xA0, 0xA0)
#define C_OFF       COL(0x60, 0x60, 0x60)      /* desligado sobre preto */
#define C_FRAME     COL(0x21, 0x4C, 0x9C)      /* azul do localizador */
#define C_FRAMELT   COL(0x7F, 0xAC, 0xE4)
#define C_SLATE     COL(0x31, 0x44, 0x6E)      /* faixas de painel */
#define C_STEEL     COL(0x7E, 0x8A, 0x9F)
#define C_STEELDK   COL(0x4E, 0x5B, 0x78)
#define C_GHOST     COL(0xDE, 0xDE, 0xDE)
#define C_TITLE     COL(0x4A, 0x4E, 0x48)
#define C_TEXT      COL(0x20, 0x20, 0x20)
#define C_MUTED     COL(0x5C, 0x5C, 0x5C)
#define C_LINK      COL(0x2B, 0x4C, 0x9A)
#define C_RULE      COL(0xCC, 0xCC, 0xCC)
#define C_TAN       COL(0xD8, 0xD4, 0xC6)      /* seleção e trilho da rolagem */
#define C_TANDK     COL(0x9C, 0x98, 0x88)
#define C_COVER     COL(0x15, 0x2A, 0x80)      /* página inicial */
#define C_COVER2    COL(0x2A, 0x4C, 0xAC)
#define C_GOLD      COL(0xD0, 0xA8, 0x48)
#define C_OLIVE     COL(0x6B, 0x8A, 0x58)
#define C_ORANGE    COL(0xC8, 0x70, 0x30)
#define C_NIGHT     COL(0x14, 0x34, 0x2C)
#define C_LAND      COL(0xF2, 0xEC, 0xD4)      /* papel do atlas */
#define C_LANDOUT   COL(0xE2, 0xDA, 0xBC)
#define C_GRAT      COL(0xD0, 0xC4, 0x9E)
#define C_GRATTXT   COL(0x86, 0x76, 0x50)
#define C_RING      COL(0x7C, 0x98, 0xB8)
#define C_RINGTXT   COL(0x3C, 0x5C, 0x88)
#define C_PLACE     COL(0x6C, 0x40, 0x28)
#define C_RED       COL(0xC4, 0x18, 0x18)
#define C_AMBER     COL(0xE0, 0x98, 0x20)
#define C_GREEN     COL(0x38, 0xA0, 0x50)
#define NRAMP       22                         /* degraus de 2.000 pés */

static const COLORREF g_fixed[] = {
    C_BLACK, C_WHITE, C_LINE, C_CAPTION, C_OFF, C_FRAME, C_FRAMELT, C_SLATE, C_STEEL, C_STEELDK, C_GHOST, C_TITLE,
    C_TEXT, C_MUTED, C_LINK, C_RULE, C_TAN, C_TANDK, C_COVER, C_COVER2, C_GOLD, C_OLIVE, C_ORANGE, C_NIGHT, C_LAND,
    C_LANDOUT, C_GRAT, C_GRATTXT, C_RING, C_RINGTXT, C_PLACE, C_RED, C_AMBER, C_GREEN
};
#define NFIXED ((int)(sizeof(g_fixed) / sizeof(g_fixed[0])))
static COLORREF g_ramp[NRAMP];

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
    return COL((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255));
}

/* Mesma ideia do tar1090 (laranja perto do chão, verde, azul e roxo lá em cima), mais escura para o papel claro. */
static void make_ramp(void)
{
    int i;
    for (i = 0; i < NRAMP; i++) {
        double alt = i * 2000.0, h;
        if (alt <= 8000) h = 20 + alt * 52.0 / 8000;
        else if (alt <= 11000) h = 72 + (alt - 8000) * 68.0 / 3000;
        else if (alt <= 40000) h = 140 + (alt - 11000) * 160.0 / 29000;
        else h = 300;
        g_ramp[i] = hsl(h, 0.85, (h > 40 && h < 190) ? 0.36 : 0.46);
    }
}

static COLORREF alt_color(int alt)
{
    int i;
    if (alt == ALT_GROUND || alt == NO_VALUE) return C_LINE;
    i = alt < 0 ? 0 : (alt + 1000) / 2000;
    return g_ramp[i >= NRAMP ? NRAMP - 1 : i];
}

static COLORREF plane_color(const PLANE *p)
{
    return is_emergency(p) ? C_RED : alt_color(p->alt);
}

/* 256 cores: paleta com as cores do programa, a escala de altitude e, no resto, as cores da foto */
static void make_palette(void)
{
    static union { LOGPALETTE lp; char room[sizeof(LOGPALETTE) + 256 * sizeof(PALETTEENTRY)]; } u;
    HDC dc = GetDC(NULL);
    int i, n = 0, paletted = (GetDeviceCaps(dc, RASTERCAPS) & RC_PALETTE) != 0;
    ReleaseDC(NULL, dc);
    if (g_pal) DeleteObject(g_pal);
    g_pal = NULL;
    if (!paletted) return;
#define PUTCOLOR(red, green, blue) (u.lp.palPalEntry[n].peRed = (BYTE)(red), u.lp.palPalEntry[n].peGreen = (BYTE)(green), \
                                    u.lp.palPalEntry[n].peBlue = (BYTE)(blue), u.lp.palPalEntry[n].peFlags = 0, n++)
    for (i = 0; i < NFIXED; i++) PUTCOLOR(GetRValue(g_fixed[i]), GetGValue(g_fixed[i]), GetBValue(g_fixed[i]));
    for (i = 0; i < NRAMP; i++) PUTCOLOR(GetRValue(g_ramp[i]), GetGValue(g_ramp[i]), GetBValue(g_ramp[i]));
    if (g_photo_state == PH_OK && g_photo_bmi->bmiHeader.biBitCount == 8) {
        int used = (int)g_photo_bmi->bmiHeader.biClrUsed, room = 236 - n;
        if (used <= 0 || used > 256) used = 256;
        /* a paleta da foto vem ordenada; amostrar por igual cobre todos os tons */
        for (i = 0; i < room && i < used; i++) {
            const RGBQUAD *q = &g_photo_bmi->bmiColors[used <= room ? i : i * used / room];
            PUTCOLOR(q->rgbRed, q->rgbGreen, q->rgbBlue);
        }
    }
#undef PUTCOLOR
    u.lp.palVersion = 0x300;
    u.lp.palNumEntries = (WORD)n;
    g_pal = CreatePalette(&u.lp);
}

static void use_palette(HDC dc)
{
    if (!g_pal) return;
    SelectPalette(dc, g_pal, FALSE);
    RealizePalette(dc);
}

/* refaz a paleta (foto nova, mudança de vídeo) e repinta */
static void palette_changed(void)
{
    HDC dc;
    make_palette();
    g_base_ok = 0;
    if (g_pal) {
        dc = GetDC(g_main);
        use_palette(dc);
        ReleaseDC(g_main, dc);
    }
    RedrawWindow(g_main, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

/* ------------------------------------------------------------------ desenho */

typedef struct {
    PAINTSTRUCT ps;
    HDC dc, mem;
    HBITMAP bmp;
    HGDIOBJ old;
    int w, h;
} BUFFER;

/* toda janela pinta num bitmap e copia de uma vez: não pisca */
static HDC buffer_begin(HWND hwnd, BUFFER *b)
{
    RECT rc;
    b->dc = BeginPaint(hwnd, &b->ps);
    use_palette(b->dc);
    GetClientRect(hwnd, &rc);
    b->w = rc.right;
    b->h = rc.bottom;
    b->mem = CreateCompatibleDC(b->dc);
    b->bmp = CreateCompatibleBitmap(b->dc, rc.right > 0 ? rc.right : 1, rc.bottom > 0 ? rc.bottom : 1);
    b->old = SelectObject(b->mem, b->bmp);
    use_palette(b->mem);
    SetBkMode(b->mem, TRANSPARENT);
    IntersectClipRect(b->mem, b->ps.rcPaint.left, b->ps.rcPaint.top, b->ps.rcPaint.right, b->ps.rcPaint.bottom);
    return b->mem;
}

static void buffer_end(HWND hwnd, BUFFER *b)
{
    const RECT *r = &b->ps.rcPaint;
    BitBlt(b->dc, r->left, r->top, r->right - r->left, r->bottom - r->top, b->mem, r->left, r->top, SRCCOPY);
    SelectObject(b->mem, b->old);
    DeleteObject(b->bmp);
    DeleteDC(b->mem);
    EndPaint(hwnd, &b->ps);
}

static int CALLBACK font_found(const LOGFONT *lf, const TEXTMETRIC *tm, DWORD type, LPARAM lp)
{
    (void)lf;
    (void)tm;
    (void)type;
    *(int *)lp = 1;
    return 0;
}

/* usa a fonte pedida se existir (Tahoma, Verdana e Georgia não vêm no Windows 95), senão a reserva */
static HFONT make_font(int height, int weight, const char *face, const char *fallback)
{
    HDC dc = GetDC(NULL);
    int found = 0;
    EnumFontFamilies(dc, face, (FONTENUMPROC)font_found, (LPARAM)&found);
    ReleaseDC(NULL, dc);
    return CreateFont(height, 0, 0, 0, weight, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                      CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, found ? face : fallback);
}

static void fill_rect(HDC dc, int l, int t, int r, int b, COLORREF color)
{
    RECT rc;
    HBRUSH br = CreateSolidBrush(color);
    SetRect(&rc, l, t, r, b);
    FillRect(dc, &rc, br);
    DeleteObject(br);
}

static void frame_rect(HDC dc, int l, int t, int r, int b, COLORREF color)
{
    RECT rc;
    HBRUSH br = CreateSolidBrush(color);
    SetRect(&rc, l, t, r, b);
    FrameRect(dc, &rc, br);
    DeleteObject(br);
}

static void polygon(HDC dc, const POINT *pts, int n, COLORREF fill, COLORREF edge)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, edge);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    Polygon(dc, pts, n);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

/* círculo; fill = CLR_INVALID deixa vazado */
static void circle(HDC dc, int x, int y, int r, COLORREF fill, COLORREF edge)
{
    HBRUSH br = fill == CLR_INVALID ? (HBRUSH)GetStockObject(HOLLOW_BRUSH) : CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, edge);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    Ellipse(dc, x - r, y - r, x + r + 1, y + r + 1);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    if (fill != CLR_INVALID) DeleteObject(br);
    DeleteObject(pen);
}

/* seta cheia de 4 pixels: dir 0 = cima, 1 = baixo, 2 = esquerda, 3 = direita */
static void arrow(HDC dc, int cx, int cy, int dir, COLORREF color)
{
    int i;
    for (i = 0; i < 4; i++) {
        if (dir == 0) fill_rect(dc, cx - i, cy - 2 + i, cx + i + 1, cy - 1 + i, color);
        else if (dir == 1) fill_rect(dc, cx - i, cy + 1 - i, cx + i + 1, cy + 2 - i, color);
        else if (dir == 2) fill_rect(dc, cx - 2 + i, cy - i, cx - 1 + i, cy + i + 1, color);
        else fill_rect(dc, cx + 1 - i, cy - i, cx + 2 - i, cy + i + 1, color);
    }
}

static void text_at(HDC dc, HFONT font, COLORREF color, RECT *r, const char *text, UINT flags)
{
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawText(dc, text, -1, r, flags);
    SelectObject(dc, old);
}

#define TX_LEFT   (DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS)
#define TX_RIGHT  (DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS)
#define TX_CENTER (DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX)

static void text_box(HDC dc, HFONT font, COLORREF color, int l, int t, int r, int b, const char *text, UINT flags)
{
    RECT rc;
    SetRect(&rc, l, t, r, b);
    text_at(dc, font, color, &rc, text, flags);
}

static void text_xy(HDC dc, HFONT font, COLORREF color, int x, int y, const char *text)
{
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    TextOut(dc, x, y, text, (int)strlen(text));
    SelectObject(dc, old);
}

static int text_width(HDC dc, HFONT font, const char *text)
{
    SIZE sz;
    HGDIOBJ old = SelectObject(dc, font);
    GetTextExtentPoint32(dc, text, (int)strlen(text), &sz);
    SelectObject(dc, old);
    return sz.cx;
}

static void line(HDC dc, int x0, int y0, int x1, int y1)
{
    MoveToEx(dc, x0, y0, NULL);
    LineTo(dc, x1, y1);
}

/* pontilhado de foco, sempre visível sobre fundo claro ou escuro */
static void focus_rect(HDC dc, int l, int t, int r, int b)
{
    RECT rc;
    SetRect(&rc, l, t, r, b);
    SetTextColor(dc, RGB(0, 0, 0));
    SetBkColor(dc, RGB(255, 255, 255));
    DrawFocusRect(dc, &rc);
}

/* faixa de título de um painel */
static void strip(HDC dc, int l, int t, int r, COLORREF color, const char *text)
{
    fill_rect(dc, l, t, r, t + STRIP_H - 1, color);
    fill_rect(dc, l, t, r, t + 2, C_STEELDK);
    text_box(dc, g_head_font, C_WHITE, l + 8, t + 2, r - 4, t + STRIP_H - 1, text, TX_LEFT);
}

/* ------------------------------------------------------------------ rolagem */

static int sb_max(const SBAR *s) { return s->total > s->page ? s->total - s->page : 0; }

static void sb_clamp(SBAR *s)
{
    if (s->pos > sb_max(s)) s->pos = sb_max(s);
    if (s->pos < 0) s->pos = 0;
}

static void sb_thumb(const SBAR *s, int *top, int *height)
{
    int track = s->rc.bottom - s->rc.top - 2 * SB_W, h;
    h = s->total > 0 ? MulDiv(track, s->page, s->total) : track;
    if (h < 14) h = 14;
    if (h > track) h = track;
    *height = h;
    *top = s->rc.top + SB_W + (sb_max(s) ? MulDiv(track - h, s->pos, sb_max(s)) : 0);
}

static void sb_paint(HDC dc, const SBAR *s)
{
    int top, h, cx = (s->rc.left + s->rc.right) / 2, on = sb_max(s) > 0;
    if (s->rc.right <= s->rc.left) return;
    fill_rect(dc, s->rc.left, s->rc.top, s->rc.right, s->rc.bottom, C_TAN);
    arrow(dc, cx, s->rc.top + SB_W / 2, 0, on && s->pos > 0 ? C_BLACK : C_TANDK);
    arrow(dc, cx, s->rc.bottom - SB_W / 2 - 1, 1, on && s->pos < sb_max(s) ? C_BLACK : C_TANDK);
    if (!on) return;
    sb_thumb(s, &top, &h);
    fill_rect(dc, s->rc.left + 1, top, s->rc.right - 1, top + h, C_TANDK);
}

/* mensagens de mouse; line = quanto anda a seta. Devolve 1 se a barra tratou */
static int sb_mouse(HWND hwnd, SBAR *s, UINT msg, int mx, int my, int line_step)
{
    POINT pt;
    int top, h, track, old = s->pos;
    pt.x = mx;
    pt.y = my;
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        if (!PtInRect(&s->rc, pt)) return 0;
        SetCapture(hwnd);
        sb_thumb(s, &top, &h);
        s->grab = -1;
        s->step = 0;
        if (my < s->rc.top + SB_W) s->step = -line_step;
        else if (my >= s->rc.bottom - SB_W) s->step = line_step;
        else if (my < top) s->step = -s->page;
        else if (my >= top + h) s->step = s->page;
        else s->grab = my - top;
        if (s->step) {
            s->pos += s->step;
            if (s->step == line_step || s->step == -line_step) SetTimer(hwnd, TIMER_REPEAT, 300, NULL);
        }
    } else if (msg == WM_MOUSEMOVE) {
        if (GetCapture() != hwnd) return 0;
        if (s->grab >= 0) {
            sb_thumb(s, &top, &h);
            track = s->rc.bottom - s->rc.top - 2 * SB_W - h;
            if (track > 0) s->pos = MulDiv(my - s->grab - s->rc.top - SB_W, sb_max(s), track);
        }
    } else if (msg == WM_LBUTTONUP) {
        if (GetCapture() != hwnd) return 0;
        KillTimer(hwnd, TIMER_REPEAT);
        s->grab = -1;
        s->step = 0;
        ReleaseCapture();
    } else if (msg == WM_TIMER) {
        s->pos += s->step;
        SetTimer(hwnd, TIMER_REPEAT, 60, NULL);
    }
    sb_clamp(s);
    if (s->pos != old) InvalidateRect(hwnd, NULL, FALSE);
    return 1;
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

/* ------------------------------------------------------------------ painéis à vista */

static int client_width(void)
{
    RECT rc;
    GetClientRect(g_main, &rc);
    return rc.right;
}

/* em janela estreita não cabem os dois: abrir um artigo recolhe o localizador, como na enciclopédia */
static int article_wanted(void) { return g_article_on && g_sel[0] && !g_home; }

static int index_shown(void)
{
    if (!g_index_on) return 0;
    return client_width() >= NARROW_W || !article_wanted() || g_peek;
}

static int article_shown(void)
{
    return article_wanted() && (client_width() >= NARROW_W || !index_shown());
}

static void invalidate_panels(void)
{
    RECT rc;
    InvalidateRect(g_scope, NULL, FALSE);
    InvalidateRect(g_head, NULL, FALSE);
    InvalidateRect(g_article, NULL, FALSE);
    InvalidateRect(g_list, NULL, FALSE);
    GetClientRect(g_main, &rc);
    rc.top = rc.bottom - EDGE - FOOT_H;
    InvalidateRect(g_main, &rc, FALSE);
}

/* ------------------------------------------------------------------ lista */

static void lower(char *out, const char *in, int size)
{
    copyz(out, in, size);
    CharLower(out);
}

static int contains(const char *text, const char *query)
{
    char tmp[64];
    lower(tmp, text, sizeof(tmp));
    return strstr(tmp, query) != NULL;
}

static int passes_filter(const PLANE *p)
{
    switch (g_filter) {
    case FILTER_AIR:     if (p->alt == ALT_GROUND) return 0; break;
    case FILTER_GROUND:  if (p->alt != ALT_GROUND) return 0; break;
    case FILTER_SPECIAL: if (!is_emergency(p) && !p->rare[0]) return 0; break;
    case FILTER_RANGE:   if (p->dist < 0 || p->dist > g_ranges[g_range_idx]) return 0; break;
    }
    if (!g_query[0]) return 1;
    return contains(p->flight, g_query) || contains(p->reg, g_query) || contains(p->type, g_query) ||
           contains(p->desc, g_query) || contains(p->op, g_query) || contains(p->country, g_query) ||
           contains(p->squawk, g_query) || contains(p->hex, g_query);
}

static int selected_row(void)
{
    int i;
    for (i = 0; i < g_nrows; i++)
        if (g_sel[0] && !strcmp(g_planes[g_order[i]].hex, g_sel)) return i;
    return -1;
}

static void fill_list(void)
{
    int i;
    g_nrows = 0;
    for (i = 0; i < g_nplanes; i++)
        if (passes_filter(&g_planes[i])) g_order[g_nrows++] = i;
    qsort(g_order, g_nrows, sizeof(int), compare_order);
    g_list_sb.total = g_nrows;
    sb_clamp(&g_list_sb);
    InvalidateRect(g_list, NULL, FALSE);
}

static void ensure_visible(void)
{
    int row = selected_row();
    if (row < 0) return;
    if (row < g_list_sb.pos) g_list_sb.pos = row;
    if (row >= g_list_sb.pos + g_list_sb.page) g_list_sb.pos = row - g_list_sb.page + 1;
    sb_clamp(&g_list_sb);
}

static void sort_by(int c)
{
    if (g_sort == c) g_sort_desc = !g_sort_desc;
    else {
        g_sort = c;
        g_sort_desc = (c == COL_ALT || c == COL_GS);
    }
    fill_list();
    ensure_visible();
}

/* ------------------------------------------------------------------ foto */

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

#define BMP_HEAD 14                              /* o BITMAPFILEHEADER no arquivo, sem folga entre os campos */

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
            const unsigned char *bmp = (const unsigned char *)nl + 2;
            int left = reply->len - (int)(nl + 2 - reply->data);
            long bits = left > BMP_HEAD ? (long)(bmp[10] | bmp[11] << 8 | (DWORD)bmp[12] << 16 | (DWORD)bmp[13] << 24) - BMP_HEAD : 0;
            n = split_tabs(reply->data, f, 4);
            copyz(g_photo_by, n > 1 ? f[1] : "", sizeof(g_photo_by));
            left -= BMP_HEAD;
            if (left > (int)sizeof(BITMAPINFOHEADER) && bmp[0] == 'B' && bmp[1] == 'M') {
                /* o BITMAPINFO vai para o começo da memória: no PowerPC ele precisa estar alinhado */
                BITMAPINFOHEADER *ih = (BITMAPINFOHEADER *)reply->data;
                memmove(reply->data, bmp + BMP_HEAD, (size_t)left);
                if (ih->biSize >= sizeof(BITMAPINFOHEADER) && (ih->biBitCount == 8 || ih->biBitCount == 24) &&
                    bits > 0 && bits < left) {
                    g_photo_bmi = (BITMAPINFO *)ih;
                    g_photo_bits = reply->data + bits;
                    g_photo_data = reply->data;
                    reply->data = NULL;
                    g_photo_state = PH_OK;
                }
            }
        } else if (!strcmp(reply->data, "NADA")) g_photo_state = PH_NOTHING;
        else if (!strcmp(reply->data, "ESPERA")) g_photo_state = PH_LATER;
    }
    free(reply->data);
    free(reply);
    if (g_pal && g_photo_state == PH_OK) palette_changed();     /* em 256 cores a foto entra na paleta */
    InvalidateRect(g_article, NULL, FALSE);
}

/* ------------------------------------------------------------------ seleção e histórico */

static void show_selection(void)
{
    g_art_sb.pos = 0;
    photo_want();
    ensure_visible();
    update_buttons();
    layout();
    invalidate_panels();
}

static void select_plane(const char *hex, int from_list)
{
    char wanted[8];
    copyz(wanted, hex, sizeof(wanted));
    if (wanted[0] && strcmp(wanted, g_sel)) {
        /* artigo novo: apaga o que estava à frente e entra no fim do histórico */
        if (g_hpos < 0 || strcmp(g_history[g_hpos], wanted)) {
            if (g_hpos == MAX_HISTORY - 1) {
                memmove(g_history[0], g_history[1], (size_t)(MAX_HISTORY - 1) * sizeof(g_history[0]));
                g_hpos--;
            }
            copyz(g_history[++g_hpos], wanted, sizeof(g_history[0]));
            g_nhistory = g_hpos + 1;
        }
    }
    copyz(g_sel, wanted, sizeof(g_sel));
    if (wanted[0]) {
        g_home = 0;
        if (!from_list) g_peek = 0;
    }
    show_selection();
}

static void history_go(int delta)
{
    int pos = g_sel[0] || delta > 0 ? g_hpos + delta : g_hpos;   /* sem artigo aberto, voltar reabre o último */
    if (pos < 0 || pos >= g_nhistory) return;
    g_hpos = pos;
    g_home = 0;
    copyz(g_sel, g_history[pos], sizeof(g_sel));
    show_selection();
}

/* setas no mapa e na lista andam pela ordem da lista */
static void step_selection(int delta, int from_list)
{
    int row = selected_row();
    if (!g_nrows) return;
    row = row < 0 ? (delta > 0 ? 0 : g_nrows - 1) : row + delta;
    if (row < 0) row = 0;
    if (row >= g_nrows) row = g_nrows - 1;
    if (from_list) g_peek = 1;
    select_plane(g_planes[g_order[row]].hex, from_list);
}

static void go_home(int home)
{
    g_home = home;
    g_home_asked = home;
    g_home_sel = 0;
    layout();
    invalidate_panels();
}

/* ------------------------------------------------------------------ avisos */

static int was_alerted(const char *hex)
{
    int i;
    for (i = 0; i < g_nalerted && i < MAX_ALERTED; i++)
        if (!strcmp(g_alerted[i], hex)) return 1;
    return 0;
}


static void alert_drop(void)
{
    if (g_nqueue > 0) {
        memmove(g_queue[0], g_queue[1], (size_t)(MAX_QUEUE - 1) * sizeof(g_queue[0]));
        g_nqueue--;
    }
    g_alert_since = GetTickCount();
}

static void alert_pop(void)
{
    alert_drop();
    if (!g_nqueue) KillTimer(g_main, TIMER_ALERT);
    InvalidateRect(g_scope, NULL, FALSE);
}

static void alert_open(void)
{
    char hex[8];
    if (!g_nqueue) return;
    copyz(hex, g_queue[0], sizeof(hex));
    alert_pop();
    select_plane(hex, 0);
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
    if (g_home && !g_home_asked && g_have_rx) {      /* chegou dado: da página inicial para o mapa */
        g_home = 0;
        layout();
    }
    invalidate_panels();
}

/* ------------------------------------------------------------------ mapa */

static int g_cx, g_cy, g_radius;

static void map_metrics(int w, int h)
{
    int room = h - STRIP_H;
    g_cx = w / 2;
    g_cy = STRIP_H + room / 2;
    g_radius = (w < room ? w : room) / 2 - 18;
    if (g_radius < 40) g_radius = 40;
}

static void project(double lat, double lon, int *x, int *y)
{
    double ex = (lon - g_lon0) * cos(g_lat0 * PI / 180) * 111.32;
    double ny = (lat - g_lat0) * 110.57;
    double k = (double)g_radius / g_ranges[g_range_idx];
    *x = g_cx + (int)floor(ex * k + 0.5);
    *y = g_cy - (int)floor(ny * k + 0.5);
}

static const POINT g_plane_shape[] = {
    {0, -8}, {1, -6}, {1, -2}, {7, 2}, {7, 3}, {1, 1}, {1, 5}, {3, 7}, {3, 8}, {0, 7},
    {-3, 8}, {-3, 7}, {-1, 5}, {-1, 1}, {-7, 3}, {-7, 2}, {-1, -2}, {-1, -6}
};
#define NSHAPE ((int)(sizeof(g_plane_shape) / sizeof(g_plane_shape[0])))

static void draw_plane_icon(HDC dc, int x, int y, int track, double scale, COLORREF fill, COLORREF edge)
{
    POINT pts[NSHAPE];
    double a = (track == NO_VALUE ? 0 : track) * PI / 180, c = cos(a) * scale, s = sin(a) * scale;
    int i;
    for (i = 0; i < NSHAPE; i++) {
        double px = g_plane_shape[i].x, py = g_plane_shape[i].y;
        pts[i].x = x + (int)floor(px * c - py * s + 0.5);
        pts[i].y = y + (int)floor(px * s + py * c + 0.5);
    }
    polygon(dc, pts, NSHAPE, fill, edge);
}

/* 20,5 -> 20°30' com a letra do hemisfério */
static void degree_text(char *out, double v, const char *pos, const char *neg)
{
    int minutes = (int)floor(fabs(v) * 60 + 0.5);
    if (minutes % 60) sprintf(out, "%d°%02d' %s", minutes / 60, minutes % 60, v < 0 ? neg : pos);
    else sprintf(out, "%d° %s", minutes / 60, v < 0 ? neg : pos);
}

/* rótulos já desenhados nesta pintura, para não empilhar texto em cima de texto */
#define MAX_LABELS (2 * MAX_PLANES + 1)
static RECT g_label_rc[MAX_LABELS];
static int g_nlabels;

static int label_free(int x, int y, int w, int h)
{
    RECT r, tmp;
    int i;
    SetRect(&r, x, y, x + w, y + h);
    for (i = 0; i < g_nlabels; i++)
        if (IntersectRect(&tmp, &r, &g_label_rc[i])) return 0;
    if (g_nlabels < MAX_LABELS) g_label_rc[g_nlabels++] = r;
    return 1;
}

/* a parte do mapa que não muda a cada atualização: papel, graticulado, anéis e cidades */
static void draw_base(HDC dc, int w, int h)
{
    HPEN pen;
    HGDIOBJ oldpen;
    RECT tr;
    char buf[48];
    int i, x, y, k, range = g_ranges[g_range_idx];
    fill_rect(dc, 0, 0, w, h, C_LANDOUT);
    circle(dc, g_cx, g_cy, g_radius, C_LAND, C_RING);

    if (g_have_rx) {
        double step = g_grat[g_range_idx], v, half_lat, half_lon;
        double km_px = (double)range / g_radius;
        half_lat = h * km_px / 110.57;
        half_lon = w * km_px / (cos(g_lat0 * PI / 180) * 111.32);
        pen = CreatePen(PS_SOLID, 1, C_GRAT);
        oldpen = SelectObject(dc, pen);
        for (v = floor((g_lat0 - half_lat) / step) * step; v < g_lat0 + half_lat; v += step) {
            project(v, g_lon0, &x, &y);
            line(dc, 0, y, w, y);
        }
        for (v = floor((g_lon0 - half_lon) / step) * step; v < g_lon0 + half_lon; v += step) {
            project(g_lat0, v, &x, &y);
            line(dc, x, 0, x, h);
        }
        SelectObject(dc, oldpen);
        DeleteObject(pen);
        for (v = floor((g_lat0 - half_lat) / step) * step; v < g_lat0 + half_lat; v += step) {
            project(v, g_lon0, &x, &y);
            degree_text(buf, v, "N", "S");
            if (y > STRIP_H + 24 && y < h - 48) text_xy(dc, g_small, C_GRATTXT, 3, y + 1, buf);
        }
        for (v = floor((g_lon0 - half_lon) / step) * step; v < g_lon0 + half_lon; v += step) {
            project(g_lat0, v, &x, &y);
            degree_text(buf, v, "L", "O");
            if (x > 40 && x < w - 40) text_xy(dc, g_small, C_GRATTXT, x + 3, STRIP_H + 2, buf);
        }
    }

    /* anéis de distância e marcas de 10 em 10 graus */
    for (i = 1; i <= 4; i++) circle(dc, g_cx, g_cy, g_radius * i / 4, CLR_INVALID, C_RING);
    pen = CreatePen(PS_SOLID, 1, C_RING);
    oldpen = SelectObject(dc, pen);
    for (i = 0; i < 360; i += 10) {
        double a = i * PI / 180;
        k = g_radius - ((i % 30) ? 4 : 8);
        line(dc, g_cx + (int)(sin(a) * g_radius), g_cy - (int)(cos(a) * g_radius),
             g_cx + (int)(sin(a) * k), g_cy - (int)(cos(a) * k));
    }
    SelectObject(dc, oldpen);
    DeleteObject(pen);
    for (i = 1; i <= 4; i++) {
        k = (int)(g_radius * i / 4 * 0.7071);
        if (g_radius < 90 && i % 2) continue;            /* mapa pequeno: só metade dos números */
        if (range * i % 4) sprintf(buf, "%d,%d", range * i / 4, range * i % 4 * 10 / 4);
        else sprintf(buf, "%d km", range * i / 4);
        text_xy(dc, g_small, C_RINGTXT, g_cx + k + 3, g_cy - k - 11, buf);
    }
    SetRect(&tr, g_cx - 20, g_cy - g_radius - 16, g_cx + 20, g_cy - g_radius);
    text_at(dc, g_bold, C_RINGTXT, &tr, "N", TX_CENTER);
    SetRect(&tr, g_cx - 20, g_cy + g_radius + 2, g_cx + 20, g_cy + g_radius + 16);
    text_at(dc, g_bold, C_RINGTXT, &tr, "S", TX_CENTER);
    SetRect(&tr, g_cx + g_radius + 2, g_cy - 8, g_cx + g_radius + 18, g_cy + 8);
    text_at(dc, g_bold, C_RINGTXT, &tr, "L", TX_CENTER);
    SetRect(&tr, g_cx - g_radius - 18, g_cy - 8, g_cx - g_radius - 2, g_cy + 8);
    text_at(dc, g_bold, C_RINGTXT, &tr, "O", TX_CENTER);

    if (g_places_on) {
        g_nlabels = 0;
        label_free(0, h - 36, NRAMP * 6 + 50, 36);           /* a legenda fica livre */
        label_free(w - 34, h - 58, 34, 58);
        for (i = 0; i < g_nplaces; i++) {
            project(g_place[i].lat, g_place[i].lon, &x, &y);
            if (x < 0 || x > w || y < STRIP_H || y > h) continue;
            circle(dc, x, y, 2, C_WHITE, C_PLACE);
            if (!label_free(x - 3, y - 6, 8 + text_width(dc, g_font, g_place[i].name), 12)) continue;
            text_xy(dc, g_font, C_PLACE, x + 5, y - 7, g_place[i].name);
        }
    }

    /* legenda de altitude */
    fill_rect(dc, 6, h - 34, 6 + NRAMP * 6 + 38, h - 6, C_WHITE);
    frame_rect(dc, 6, h - 34, 6 + NRAMP * 6 + 38, h - 6, C_LINE);
    for (i = 0; i < NRAMP; i++) fill_rect(dc, 12 + i * 6, h - 29, 18 + i * 6, h - 22, g_ramp[i]);
    text_xy(dc, g_small, C_TEXT, 12, h - 19, "0");
    text_xy(dc, g_small, C_TEXT, 12 + 30 - 5, h - 19, "10");
    text_xy(dc, g_small, C_TEXT, 12 + 60 - 5, h - 19, "20");
    text_xy(dc, g_small, C_TEXT, 12 + 90 - 5, h - 19, "30");
    text_xy(dc, g_small, C_TEXT, 12 + 120 - 5, h - 19, "40 mil pés");
}

static void level_text(char *out, const PLANE *p)
{
    if (p->alt == ALT_GROUND) strcpy(out, "solo");
    else if (p->alt != NO_VALUE) sprintf(out, "FL%03d", p->alt < 0 ? 0 : (p->alt + 50) / 100);
    else out[0] = '\0';
}

static void draw_trail(HDC dc, const PLANE *p, int width)
{
    HPEN pen = CreatePen(PS_SOLID, width, plane_color(p));
    HGDIOBJ old = SelectObject(dc, pen);
    int j, x, y;
    project(p->tlat[0], p->tlon[0], &x, &y);
    MoveToEx(dc, x, y, NULL);
    for (j = 1; j < p->ntrail; j++) {
        project(p->tlat[j], p->tlon[j], &x, &y);
        LineTo(dc, x, y);
    }
    project(p->lat, p->lon, &x, &y);
    LineTo(dc, x, y);
    SelectObject(dc, old);
    DeleteObject(pen);
}

static void draw_planes(HDC dc, int w, int h)
{
    char buf[48], level[12];
    int i, x, y, tw;
    PLANE *p, *sel = g_sel[0] ? find_plane(g_sel) : NULL;
    if (sel && (!sel->has_pos || !g_have_rx)) sel = NULL;
    if (g_trails && g_have_rx)
        for (i = 0; i < g_nplanes; i++) {
            p = &g_planes[i];
            if (p->ntrail >= 2 && p->has_pos) draw_trail(dc, p, p == sel ? 2 : 1);
        }
    /* o selecionado reserva o lugar do rótulo primeiro e é desenhado por último, por cima */
    g_nlabels = 0;
    if (sel) {
        project(sel->lat, sel->lon, &x, &y);
        label_free(x + 14, y - 10, 100, 18);
    }
    for (i = 0; i < g_nplanes && g_have_rx; i++) {   /* rótulo também não cobre outro avião */
        if (!g_planes[i].has_pos) continue;
        project(g_planes[i].lat, g_planes[i].lon, &x, &y);
        if (g_nlabels < MAX_LABELS) SetRect(&g_label_rc[g_nlabels++], x - 6, y - 6, x + 6, y + 6);
    }
    for (i = 0; i < g_nplanes; i++) {
        p = &g_planes[i];
        if (!p->has_pos || !g_have_rx || p == sel) continue;
        project(p->lat, p->lon, &x, &y);
        if (x < -10 || x > w + 10 || y < STRIP_H - 10 || y > h + 10) continue;
        draw_plane_icon(dc, x, y, p->track, 1.0, plane_color(p), plane_color(p));
        if (!g_labels) continue;
        tw = text_width(dc, g_small, plane_name(p));
        if (tw < 26) tw = 26;
        if (!label_free(x + 10, y - 11, tw, 20)) continue;
        level_text(level, p);
        text_xy(dc, g_small, is_emergency(p) ? C_RED : C_BLACK, x + 10, y - 11, plane_name(p));
        text_xy(dc, g_small, C_MUTED, x + 10, y - 1, level);
    }
    /* casa: o receptor no centro */
    if (g_have_rx) {
        POINT house[5];
        house[0].x = g_cx;     house[0].y = g_cy - 6;
        house[1].x = g_cx + 5; house[1].y = g_cy - 1;
        house[2].x = g_cx + 4; house[2].y = g_cy + 5;
        house[3].x = g_cx - 4; house[3].y = g_cy + 5;
        house[4].x = g_cx - 5; house[4].y = g_cy - 1;
        polygon(dc, house, 5, C_RED, C_WHITE);
    }
    if (sel) {
        project(sel->lat, sel->lon, &x, &y);
        circle(dc, x, y, 13, CLR_INVALID, C_BLACK);
        circle(dc, x, y, 12, CLR_INVALID, C_GOLD);
        draw_plane_icon(dc, x, y, sel->track, 1.0, plane_color(sel), C_BLACK);
        level_text(level, sel);
        sprintf(buf, "%s  %s", plane_name(sel), level);
        tw = text_width(dc, g_font, buf) + 24;
        if (x + 16 + tw > w) x -= tw + 32;               /* perto da margem: rótulo do outro lado */
        fill_rect(dc, x + 16, y - 9, x + 16 + tw, y + 9, C_BLACK);
        frame_rect(dc, x + 16, y - 9, x + 16 + tw, y + 9, C_WHITE);
        frame_rect(dc, x + 21, y - 4, x + 30, y + 5, C_GOLD);
        fill_rect(dc, x + 23, y - 2, x + 28, y + 3, C_GOLD);
        text_box(dc, g_font, C_WHITE, x + 35, y - 9, x + 16 + tw, y + 9, buf, TX_LEFT);
    }
}

static void draw_zoom_button(HDC dc, const RECT *r, int plus, int enabled)
{
    int cx = (r->left + r->right) / 2, cy = (r->top + r->bottom) / 2;
    fill_rect(dc, r->left, r->top, r->right, r->bottom, enabled ? C_SLATE : C_STEEL);
    frame_rect(dc, r->left, r->top, r->right, r->bottom, C_WHITE);
    fill_rect(dc, cx - 4, cy - 1, cx + 5, cy + 1, C_WHITE);
    if (plus) fill_rect(dc, cx, cy - 5, cx + 2, cy + 5, C_WHITE);
}

static void draw_alert(HDC dc, int w)
{
    PLANE *p;
    char buf[96], line2[128];
    int emerg, bw, bx, by = STRIP_H + 16;
    SetRectEmpty(&g_alert_rc);
    SetRectEmpty(&g_alert_close);
    while (g_alerts && g_nqueue > 0 && !find_plane(g_queue[0])) alert_drop();   /* saiu do alcance: próximo */
    if (!g_alerts || !g_nqueue) return;
    p = find_plane(g_queue[0]);
    emerg = is_emergency(p);
    bw = w - 16 < 360 ? w - 16 : 360;
    bx = (w - bw) / 2;
    SetRect(&g_alert_rc, bx, by, bx + bw, by + 40);
    fill_rect(dc, bx, by, bx + bw, by + 40, C_BLACK);
    fill_rect(dc, bx, by, bx + 8, by + 40, emerg ? C_RED : C_AMBER);
    frame_rect(dc, bx, by, bx + bw, by + 40, C_WHITE);
    if (emerg) sprintf(buf, bw < 300 ? "%s em emergência" : "EMERGÊNCIA %s: %s",
                       bw < 300 ? plane_name(p) : p->emerg[0] ? p->emerg : p->squawk, plane_name(p));
    else sprintf(buf, "%s: %s", bw < 300 ? "Raro" : "Avião raro", plane_name(p));
    text_box(dc, g_bold, emerg ? C_WHITE : C_AMBER, bx + 16, by + 4, bx + bw - (g_nqueue > 1 ? 46 : 24), by + 20, buf, TX_LEFT);
    line2[0] = '\0';
    if (!emerg) sprintf(line2, "%.20s, ", p->rare);
    copyz(line2 + strlen(line2), p->desc[0] ? p->desc : p->type, 40);
    if (p->dist >= 0) sprintf(line2 + strlen(line2), "%s%.0f km a %03.0f°", line2[0] ? ", " : "", p->dist, p->brg);
    text_box(dc, g_font, C_GHOST, bx + 16, by + 20, bx + bw - 8, by + 36, line2, TX_LEFT);
    if (g_nqueue > 1) {
        sprintf(buf, "+%d", g_nqueue - 1);
        text_box(dc, g_bold, C_WHITE, bx + bw - 46, by + 4, bx + bw - 24, by + 20, buf, TX_RIGHT);
    }
    SetRect(&g_alert_close, bx + bw - 22, by + 2, bx + bw - 4, by + 20);
    text_at(dc, g_bold, C_WHITE, &g_alert_close, "×", TX_CENTER);
}

static void paint_map(HDC mem, int w, int h)
{
    HDC bdc;
    HGDIOBJ old;
    char buf[128];
    PLANE *sel = g_sel[0] ? find_plane(g_sel) : NULL;
    int x;
    map_metrics(w, h);
    bdc = CreateCompatibleDC(mem);
    if (!g_base || g_base_w != w || g_base_h != h) {
        if (g_base) DeleteObject(g_base);
        g_base = CreateCompatibleBitmap(mem, w, h);
        g_base_w = w;
        g_base_h = h;
        g_base_ok = 0;
    }
    old = SelectObject(bdc, g_base);
    use_palette(bdc);
    SetBkMode(bdc, TRANSPARENT);
    if (!g_base_ok) {
        draw_base(bdc, w, h);
        g_base_ok = 1;
    }
    BitBlt(mem, 0, 0, w, h, bdc, 0, 0, SRCCOPY);
    SelectObject(bdc, old);
    DeleteDC(bdc);

    draw_planes(mem, w, h);

    strip(mem, 0, 0, w, C_SLATE, "Mapa");
    x = 8 + text_width(mem, g_head_font, "Mapa") + 8;
    fill_rect(mem, x, 5, x + 1, STRIP_H - 4, C_STEEL);
    sprintf(buf, "alcance de %d km", g_ranges[g_range_idx]);
    if (sel && !article_shown()) {
        sprintf(buf + strlen(buf), "; %s", plane_name(sel));
        if (sel->dist >= 0) sprintf(buf + strlen(buf), " a %.0f km, %03.0f°", sel->dist, sel->brg);
    }
    if (!sel && w > 420) strcat(buf, "; clique num avião para abrir o artigo dele");
    text_box(mem, g_font, C_WHITE, x + 8, 2, w - 4, STRIP_H - 1, buf, TX_LEFT);
    if (GetFocus() == g_scope) focus_rect(mem, 3, 3, w - 3, STRIP_H - 2);

    draw_alert(mem, w);
    if (g_error == 1) {                              /* sem gateway: os aviões na tela podem estar velhos */
        fill_rect(mem, 8, h - 62, w - 8, h - 40, C_BLACK);
        text_box(mem, g_font, C_AMBER, 14, h - 62, w - 14, h - 40, g_status, TX_LEFT);
    }
    SetRect(&g_btn_in, w - 30, h - 54, w - 8, h - 32);
    SetRect(&g_btn_out, w - 30, h - 30, w - 8, h - 8);
    if (g_error == 1) OffsetRect(&g_btn_in, -24, 24);     /* deixa o aviso livre */
    draw_zoom_button(mem, &g_btn_in, 1, g_range_idx > 0);
    draw_zoom_button(mem, &g_btn_out, 0, g_range_idx < NRANGES - 1);
}

/* ------------------------------------------------------------------ página inicial */

enum { LINK_MAP, LINK_NEAR, LINK_HIGH, LINK_FIND, LINK_ABOUT, NLINKS };
static const char *g_link_text[NLINKS] = {
    "Mapa do tráfego", "O avião mais próximo", "O avião mais alto", "Localizar um voo", "Sobre o Radar 98"
};
static RECT g_link_rc[NLINKS];

static void home_link(int which)
{
    int i, best = -1;
    switch (which) {
    case LINK_MAP:
        go_home(0);
        SetFocus(g_scope);
        return;
    case LINK_FIND:
        SendMessage(g_main, WM_COMMAND, CMD_FIND, 0);
        return;
    case LINK_ABOUT:
        SendMessage(g_main, WM_COMMAND, CMD_ABOUT, 0);
        return;
    }
    for (i = 0; i < g_nplanes; i++) {
        const PLANE *p = &g_planes[i];
        if (which == LINK_NEAR && p->dist >= 0 && (best < 0 || p->dist < g_planes[best].dist)) best = i;
        if (which == LINK_HIGH && p->alt >= 0 && (best < 0 || p->alt > g_planes[best].alt)) best = i;
    }
    if (best >= 0) select_plane(g_planes[best].hex, 0);
    else go_home(0);
}

/* ilustrações da capa: vetores simples, recortados no quadro */
static void tile(HDC dc, int l, int t, int r, int b, int which)
{
    int i, w = r - l, h = b - t, saved = SaveDC(dc);
    POINT p[4];
    IntersectClipRect(dc, l, t, r, b);
    if (which == 0) {                                /* tela de radar */
        fill_rect(dc, l, t, r, b, C_NIGHT);
        p[0].x = l + w / 2;     p[0].y = t + h * 6 / 10;
        p[1].x = l + w * 8 / 10; p[1].y = t - 10;
        p[2].x = r + 20;        p[2].y = t + h / 4;
        polygon(dc, p, 3, C_OLIVE, C_OLIVE);
        for (i = 1; i <= 5; i++) circle(dc, l + w / 2, t + h * 6 / 10, h * i / 6, CLR_INVALID, C_GREEN);
        fill_rect(dc, l, t + h * 6 / 10, r, t + h * 6 / 10 + 1, C_GREEN);
        fill_rect(dc, l + w / 2, t, l + w / 2 + 1, b, C_GREEN);
        draw_plane_icon(dc, l + w * 7 / 10, t + h * 3 / 10, 210, 1.0, C_WHITE, C_WHITE);
        draw_plane_icon(dc, l + w / 4, t + h * 4 / 10, 70, 1.0, C_GOLD, C_GOLD);
    } else if (which == 1) {                         /* avião no fim da tarde */
        fill_rect(dc, l, t, r, b, C_ORANGE);
        fill_rect(dc, l, t + h * 6 / 10, r, b, C_AMBER);
        circle(dc, l + w * 7 / 10, t + h * 7 / 10, h / 4, C_LAND, C_LAND);
        fill_rect(dc, l, t + h * 8 / 10, r, b, C_PLACE);
        draw_plane_icon(dc, l + w * 4 / 10, t + h * 4 / 10, 50, w / 22.0, C_BLACK, C_BLACK);
    } else if (which == 2) {                         /* globo */
        int rad = h * 4 / 10;
        fill_rect(dc, l, t, r, b, C_BLACK);
        circle(dc, l + w / 2, t + h / 2, rad, C_RINGTXT, C_FRAMELT);
        for (i = 1; i < 3; i++) {
            HPEN pen = CreatePen(PS_SOLID, 1, C_FRAMELT);
            HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
            Ellipse(dc, l + w / 2 - rad * i / 3, t + h / 2 - rad, l + w / 2 + rad * i / 3 + 1, t + h / 2 + rad + 1);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(pen);
        }
        fill_rect(dc, l + w / 2, t + h / 2 - rad, l + w / 2 + 1, t + h / 2 + rad, C_FRAMELT);
        for (i = -1; i <= 1; i++) {
            int half = (int)(rad * (i ? 0.86 : 1.0));
            fill_rect(dc, l + w / 2 - half, t + h / 2 + i * rad / 2, l + w / 2 + half, t + h / 2 + i * rad / 2 + 1, C_FRAMELT);
        }
    } else {                                         /* pista */
        fill_rect(dc, l, t, r, b, C_FRAMELT);
        fill_rect(dc, l, t + h * 4 / 10, r, b, C_OLIVE);
        p[0].x = l + w * 45 / 100; p[0].y = t + h * 4 / 10;
        p[1].x = l + w * 55 / 100; p[1].y = t + h * 4 / 10;
        p[2].x = l + w * 9 / 10;   p[2].y = b;
        p[3].x = l + w / 10;       p[3].y = b;
        polygon(dc, p, 4, C_OFF, C_OFF);
        for (i = 0; i < 4; i++) {
            int y0 = t + h * (45 + i * 14) / 100;
            fill_rect(dc, l + w / 2 - i / 2 - 1, y0, l + w / 2 + i / 2 + 1, y0 + 2 + i * 2, C_WHITE);
        }
    }
    RestoreDC(dc, saved);
    frame_rect(dc, l, t, r, b, C_COVER2);
}

static void paint_home(HDC dc, int w, int h)
{
    int x = (w - 330) / 2, y = (h - 390) / 2, i, focus = GetFocus() == g_scope;
    char buf[200];
    if (x < 6) x = 6;
    if (y < 4) y = 4;
    if (y > 40) y = 40;
    fill_rect(dc, 0, 0, w, h, C_COVER);
    SetTextCharacterExtra(dc, 2);
    text_xy(dc, g_ghost, C_COVER2, x + 262, y + 160, "98");
    SetTextCharacterExtra(dc, 0);
    /* quadradinhos soltos em volta da composição */
    fill_rect(dc, x + 48, y + 14, x + 58, y + 24, C_OLIVE);
    fill_rect(dc, x + 268, y + 4, x + 278, y + 14, C_OLIVE);
    fill_rect(dc, x + 312, y + 32, x + 318, y + 38, C_ORANGE);
    frame_rect(dc, x + 66, y + 34, x + 112, y + 72, C_COVER2);
    tile(dc, x, y + 62, x + 92, y + 142, 1);
    tile(dc, x + 92, y + 18, x + 222, y + 124, 0);
    tile(dc, x + 222, y + 44, x + 286, y + 108, 2);
    tile(dc, x + 252, y + 108, x + 330, y + 146, 3);
    /* letreiro próprio do programa */
    fill_rect(dc, x + 60, y + 116, x + 252, y + 150, C_WHITE);
    SetTextCharacterExtra(dc, 5);
    text_box(dc, g_word, C_BLACK, x + 62, y + 116, x + 254, y + 150, "RADAR 98", TX_CENTER);
    SetTextCharacterExtra(dc, 2);
    fill_rect(dc, x + 104, y + 150, x + 288, y + 172, C_BLACK);
    text_box(dc, g_head_font, C_WHITE, x + 104, y + 150, x + 290, y + 172, "Atlas do céu ao vivo", TX_CENTER);
    SetTextCharacterExtra(dc, 0);
    fill_rect(dc, x + 98, y + 200, x + 99, y + 200 + NLINKS * 22, C_COVER2);
    for (i = 0; i < NLINKS; i++) {
        RECT *r = &g_link_rc[i];
        int tw = text_width(dc, g_head_font, g_link_text[i]);
        SetRect(r, x + 104, y + 200 + i * 22, x + 114 + tw, y + 220 + i * 22);
        circle(dc, x + 88, r->top + 10, 3, focus && i == g_home_sel ? C_GOLD : C_BLACK, C_BLACK);
        text_at(dc, g_head_font, focus && i == g_home_sel ? C_WHITE : C_FRAMELT, r, g_link_text[i], TX_CENTER);
        if (focus && i == g_home_sel) focus_rect(dc, r->left, r->top, r->right, r->bottom);
    }
    /* o que está acontecendo com os dados */
    if (g_error == 1)
        sprintf(buf, "%.150s", g_status);
    else if (!g_updated[0]) copyz(buf, g_status, sizeof(buf));
    else sprintf(buf, "%d aeronaves no ar agora, atualizado às %s.", g_nplanes, g_updated);
    i = y + 206 + NLINKS * 22;
    text_box(dc, g_font, g_error ? C_AMBER : C_GOLD, x + 6, i, w - 8, i + 30, buf, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    if (g_error == 1)
        text_box(dc, g_font, C_FRAMELT, x + 6, i + 30, w - 8, i + 60,
                 "Confira Host e Port no RADAR98.INI e se o radar98.py está rodando.", DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
}

static void paint_scope(HWND hwnd)
{
    BUFFER b;
    HDC mem = buffer_begin(hwnd, &b);
    if (g_home) paint_home(mem, b.w, b.h);
    else paint_map(mem, b.w, b.h);
    buffer_end(hwnd, &b);
}

static void zoom(int delta)
{
    int idx = g_range_idx + delta;
    if (idx < 0) idx = 0;
    if (idx >= NRANGES) idx = NRANGES - 1;
    if (idx == g_range_idx) return;
    g_range_idx = idx;
    g_base_ok = 0;
    if (g_filter == FILTER_RANGE) fill_list();
    InvalidateRect(g_scope, NULL, FALSE);
}

static int plane_near(int mx, int my)
{
    int i, x, y, d, best = -1, best_d = 15 * 15;
    if (!g_have_rx) return -1;
    for (i = 0; i < g_nplanes; i++) {
        if (!g_planes[i].has_pos) continue;
        project(g_planes[i].lat, g_planes[i].lon, &x, &y);
        d = (x - mx) * (x - mx) + (y - my) * (y - my);
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

static void scope_click(int mx, int my)
{
    POINT pt;
    int i;
    pt.x = mx;
    pt.y = my;
    if (g_home) {
        for (i = 0; i < NLINKS; i++)
            if (PtInRect(&g_link_rc[i], pt)) {
                g_home_sel = i;
                home_link(i);
                return;
            }
        return;
    }
    if (PtInRect(&g_alert_close, pt)) { alert_pop(); return; }
    if (PtInRect(&g_alert_rc, pt)) { alert_open(); return; }
    if (PtInRect(&g_btn_in, pt)) { zoom(-1); return; }
    if (PtInRect(&g_btn_out, pt)) { zoom(1); return; }
    if (my < STRIP_H) return;
    i = plane_near(mx, my);
    select_plane(i >= 0 ? g_planes[i].hex : "", 0);
}

/* texto da dica para o ponto do mapa sob o mouse */
static void scope_tip(char *out, int mx, int my)
{
    POINT pt;
    int i;
    char alt[24];
    pt.x = mx;
    pt.y = my;
    out[0] = '\0';
    if (g_home) return;
    if (PtInRect(&g_alert_close, pt)) strcpy(out, "Fecha este aviso.");
    else if (PtInRect(&g_alert_rc, pt)) strcpy(out, "Abre o artigo desta aeronave (A)");
    else if (PtInRect(&g_btn_in, pt)) strcpy(out, "Aproxima o mapa (+)");
    else if (PtInRect(&g_btn_out, pt)) strcpy(out, "Afasta o mapa (-)");
    else if (my >= STRIP_H && (i = plane_near(mx, my)) >= 0) {
        const PLANE *p = &g_planes[i];
        sprintf(out, "%s: %s", plane_name(p), p->desc[0] ? p->desc : p->type[0] ? p->type : "tipo desconhecido");
        if (p->alt == ALT_GROUND) strcat(out, ", no solo");
        else if (p->alt != NO_VALUE) {
            thousands(alt, p->alt);
            sprintf(out + strlen(out), ", %s pés", alt);
        }
    }
}

/* ------------------------------------------------------------------ janelas do mapa, lista e artigo */

static void track_tip(HWND hwnd, const char *text);

static LRESULT CALLBACK scope_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    char tip[160];
    switch (msg) {
    case WM_PAINT:
        paint_scope(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        SetFocus(hwnd);
        scope_click((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_MOUSEMOVE:
        scope_tip(tip, (short)LOWORD(lp), (short)HIWORD(lp));
        track_tip(hwnd, tip);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) != HTCLIENT) break;
        SetCursor(LoadCursor(NULL, g_home ? IDC_ARROW : IDC_CROSS));
        return TRUE;
    case WM_WHEEL:
        if (!g_home) zoom((short)HIWORD(wp) > 0 ? -1 : 1);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (g_home) {
            if (wp == VK_UP) g_home_sel = (g_home_sel + NLINKS - 1) % NLINKS;
            else if (wp == VK_DOWN) g_home_sel = (g_home_sel + 1) % NLINKS;
            else if (wp == VK_RETURN || wp == VK_SPACE) home_link(g_home_sel);
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (wp == VK_UP || wp == VK_LEFT) step_selection(-1, 0);
        else if (wp == VK_DOWN || wp == VK_RIGHT) step_selection(1, 0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* moldura azul de 3 pixels, faixa com o total, títulos das colunas, linhas e rolagem */
#define LIST_TOP (3 + STRIP_H - 2 + COLHEAD_H)

static void col_rect(int width, int col, int *l, int *r)
{
    int i, x = 0, fixed = 0;
    for (i = 1; i < NCOLS; i++) fixed += g_col_w[i];
    for (i = 0; i < col; i++) x += i == 0 ? width - fixed : g_col_w[i];
    *l = x;
    *r = x + (col == 0 ? width - fixed : g_col_w[col]);
}

static void draw_row(HDC dc, int left, int y, int w, const PLANE *p, int selected, int focus)
{
    int c, l, r;
    char buf[32];
    COLORREF fg = is_emergency(p) ? C_RED : C_TEXT;
    if (selected) {
        fill_rect(dc, left, y, left + w, y + ROW_H, C_TAN);
        frame_rect(dc, left, y, left + w, y + ROW_H, C_TANDK);
    }
    for (c = 0; c < NCOLS; c++) {
        UINT align = TX_RIGHT;
        COLORREF col = fg;
        HFONT font = g_font;
        col_rect(w, c, &l, &r);
        l += left + 2;
        r += left - 3;
        buf[0] = '\0';
        switch (c) {
        case COL_FLIGHT:
            fill_rect(dc, l + 2, y + 5, l + 8, y + 12, plane_color(p));
            l += 12;
            r += 3;
            copyz(buf, plane_name(p), sizeof(buf));
            if (!p->has_pos) col = C_MUTED;
            font = g_bold;
            align = TX_LEFT;
            break;
        case COL_TYPE:
            copyz(buf, p->type, sizeof(buf));
            l += 1;
            align = TX_LEFT;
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
        text_box(dc, font, col, l, y, r, y + ROW_H, buf, align);
    }
    if (selected && focus) focus_rect(dc, left + 1, y + 1, left + w - 1, y + ROW_H - 1);
}

static void paint_list(HWND hwnd)
{
    BUFFER b;
    HDC dc = buffer_begin(hwnd, &b);
    int i, c, l, r, y, w = b.w - 6 - SB_W, focus = GetFocus() == hwnd;
    char buf[64];
    fill_rect(dc, 0, 0, b.w, b.h, C_FRAME);
    fill_rect(dc, 3, 3 + STRIP_H - 2, b.w - 3, b.h - 3, C_WHITE);
    if (g_nrows == g_nplanes) sprintf(buf, "Aeronaves (%d)", g_nplanes);
    else sprintf(buf, "Aeronaves (%d de %d)", g_nrows, g_nplanes);
    text_box(dc, g_head_font, C_WHITE, 8, 2, b.w - 8, STRIP_H, buf, TX_LEFT);

    y = 3 + STRIP_H - 2;
    fill_rect(dc, 3, y, b.w - 3, y + COLHEAD_H - 1, C_GHOST);
    for (c = 0; c < NCOLS; c++) {
        int left = c == COL_FLIGHT || c == COL_TYPE, tw;
        HFONT font = c == g_sort ? g_bold : g_font;
        col_rect(w, c, &l, &r);
        l += 5 + (c == COL_FLIGHT ? 12 : c == COL_TYPE ? 1 : 0);
        r -= 0;
        text_box(dc, font, c == g_sort ? C_LINK : C_MUTED, l, y, r, y + COLHEAD_H - 1, g_col_title[c],
                 left ? TX_LEFT : TX_RIGHT);
        if (c != g_sort) continue;
        tw = text_width(dc, font, g_col_title[c]);
        arrow(dc, left ? l + tw + 6 : r - tw - 6, y + 8, g_sort_desc ? 1 : 0, C_LINK);
    }

    for (i = 0; i <= g_list_sb.page; i++) {
        int row = g_list_sb.pos + i;
        if (row >= g_nrows) break;
        y = LIST_TOP + i * ROW_H;
        if (y >= b.h - 3) break;
        {
            const PLANE *p = &g_planes[g_order[row]];
            draw_row(dc, 3, y, w, p, g_sel[0] && !strcmp(p->hex, g_sel), focus);
        }
    }
    if (!g_nrows)
        text_box(dc, g_bold, C_TEXT, 18, LIST_TOP + 6, 3 + w - 8, b.h - 6,
                 g_nplanes ? "Nenhum resultado." : g_updated[0] ? "Nenhuma aeronave no ar." : "Sem dados ainda.",
                 DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    if (focus && selected_row() < 0) focus_rect(dc, 5, LIST_TOP + 1, 3 + w - 2, LIST_TOP + ROW_H);
    sb_paint(dc, &g_list_sb);
    fill_rect(dc, 0, b.h - 3, b.w, b.h, C_FRAME);     /* a última linha pode passar da moldura */
    buffer_end(hwnd, &b);
}

static void list_click(int mx, int my)
{
    RECT rc;
    int c, l, r, row, w;
    GetClientRect(g_list, &rc);
    w = rc.right - 6 - SB_W;
    if (mx < 3 || mx >= 3 + w || my >= rc.bottom - 3) return;
    if (my >= LIST_TOP - COLHEAD_H && my < LIST_TOP) {
        for (c = 0; c < NCOLS; c++) {
            col_rect(w, c, &l, &r);
            if (mx - 3 >= l && mx - 3 < r) sort_by(c);
        }
        return;
    }
    if (my < LIST_TOP) return;
    row = g_list_sb.pos + (my - LIST_TOP) / ROW_H;
    if (row < g_nrows) select_plane(g_planes[g_order[row]].hex, 0);
}

static LRESULT CALLBACK list_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int mx = (short)LOWORD(lp), my = (short)HIWORD(lp);
    switch (msg) {
    case WM_PAINT:
        paint_list(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        SetRect(&g_list_sb.rc, LOWORD(lp) - 3 - SB_W, LIST_TOP - COLHEAD_H, LOWORD(lp) - 3, HIWORD(lp) - 3);
        g_list_sb.page = (HIWORD(lp) - 3 - LIST_TOP) / ROW_H;
        if (g_list_sb.page < 1) g_list_sb.page = 1;
        sb_clamp(&g_list_sb);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        SetFocus(hwnd);
        if (!sb_mouse(hwnd, &g_list_sb, msg, mx, my, 1)) list_click(mx, my);
        return 0;
    case WM_MOUSEMOVE:
        if (sb_mouse(hwnd, &g_list_sb, msg, mx, my, 1)) return 0;
        track_tip(hwnd, my >= LIST_TOP - COLHEAD_H && my < LIST_TOP && mx < g_list_sb.rc.left
                        ? "Ordena por esta coluna; clique de novo para inverter." : "");
        return 0;
    case WM_LBUTTONUP:
        sb_mouse(hwnd, &g_list_sb, msg, mx, my, 1);
        return 0;
    case WM_TIMER:
        sb_mouse(hwnd, &g_list_sb, msg, 0, 0, 1);
        return 0;
    case WM_WHEEL:
        g_list_sb.pos += (short)HIWORD(wp) > 0 ? -3 : 3;
        sb_clamp(&g_list_sb);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_UP) step_selection(-1, 1);
        else if (wp == VK_DOWN) step_selection(1, 1);
        else if (wp == VK_PRIOR) step_selection(-g_list_sb.page, 1);
        else if (wp == VK_NEXT) step_selection(g_list_sb.page, 1);
        else if (wp == VK_HOME) step_selection(-g_nplanes, 1);
        else if (wp == VK_END) step_selection(g_nplanes, 1);
        else if (wp == VK_RETURN && g_sel[0]) select_plane(g_sel, 0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* título do artigo: nome em serifa sobre a palavra fantasma */
static void paint_head(HWND hwnd)
{
    BUFFER b;
    HDC dc = buffer_begin(hwnd, &b);
    PLANE *p = g_sel[0] ? find_plane(g_sel) : NULL;
    char buf[160], alt[24];
    int right = b.w - 8, x;
    fill_rect(dc, 0, 0, b.w, b.h, C_WHITE);
    text_box(dc, g_ghost, C_GHOST, 100, 2, b.w - 6, b.h, "Artigo", DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    x = text_width(dc, g_font, "Fechar artigo (Esc)");
    SetRect(&g_head_close, right - x, 3, right, 18);
    text_at(dc, g_font, C_LINK, &g_head_close, "Fechar artigo (Esc)", TX_LEFT);
    fill_rect(dc, g_head_close.left, 17, g_head_close.right, 18, C_LINK);
    text_box(dc, g_title, C_TITLE, 10, 3, p ? g_head_close.left - 6 : b.w - 8, 38, p ? plane_name(p) : g_history[g_hpos < 0 ? 0 : g_hpos], TX_LEFT);
    if (!p) copyz(buf, "A aeronave saiu do alcance do receptor.", sizeof(buf));
    else {
        copyz(buf, p->desc[0] ? p->desc : p->type[0] ? p->type : "Tipo desconhecido", 48);
        if (p->op[0]) sprintf(buf + strlen(buf), ", %.40s", p->op);
        if (p->country[0]) sprintf(buf + strlen(buf), " (%.30s)", p->country);
        if (is_emergency(p)) sprintf(alt, "EMERGÊNCIA %.10s", p->emerg[0] ? p->emerg : p->squawk);
        else if (p->rare[0]) copyz(alt, p->rare, sizeof(alt));
        else alt[0] = '\0';
        if (alt[0]) {
            x = text_width(dc, g_bold, alt) + 12;
            fill_rect(dc, right - x, 40, right, 56, is_emergency(p) ? C_RED : C_AMBER);
            text_box(dc, g_bold, is_emergency(p) ? C_WHITE : C_BLACK, right - x, 40, right, 56, alt, TX_CENTER);
            right -= x + 8;
        }
    }
    text_box(dc, g_font, C_TEXT, 11, 40, right, 56, buf, TX_LEFT);
    buffer_end(hwnd, &b);
}

static LRESULT CALLBACK head_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    POINT pt;
    pt.x = (short)LOWORD(lp);
    pt.y = (short)HIWORD(lp);
    switch (msg) {
    case WM_PAINT:
        paint_head(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
        if (PtInRect(&g_head_close, pt)) select_plane("", 0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void fact(HDC dc, int l, int r, int *y, const char *label, const char *value)
{
    text_box(dc, g_font, C_MUTED, l, *y, l + 62, *y + 16, label, TX_LEFT);
    text_box(dc, g_bold, C_TEXT, l + 62, *y, r, *y + 16, value[0] ? value : "-", TX_LEFT);
    fill_rect(dc, l, *y + 16, r, *y + 17, C_RULE);
    *y += 18;
}

/* devolve a altura do conteúdo; com dc NULL só mede */
#define MEDIA_H (STRIP_H + PHOTO_H + 14 + 34)
#define FACTS_H (STRIP_H + 4 + 12 * 18 + 6)

static void draw_media(HDC dc, int y, int w)
{
    RECT rc;
    const char *msg;
    int x = (w - PHOTO_W) / 2, top = y + STRIP_H + 7, bottom = y + MEDIA_H - 4;
    strip(dc, 0, y, w, C_STEEL, "Multimídia");
    fill_rect(dc, 0, y + STRIP_H, w, bottom, C_STEEL);
    /* a foto no centro de uma grade */
    fill_rect(dc, 0, top - 1, w, top, C_WHITE);
    fill_rect(dc, 0, top + PHOTO_H, w, top + PHOTO_H + 1, C_WHITE);
    fill_rect(dc, x - 1, y + STRIP_H, x, top + PHOTO_H + 1, C_WHITE);
    fill_rect(dc, x + PHOTO_W, y + STRIP_H, x + PHOTO_W + 1, top + PHOTO_H + 1, C_WHITE);
    if (g_photo_state == PH_OK) {
        LONG pw = g_photo_bmi->bmiHeader.biWidth, ph = g_photo_bmi->bmiHeader.biHeight;
        if (ph < 0) ph = -ph;
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, x, top, PHOTO_W, PHOTO_H, 0, 0, pw, ph, g_photo_bits, g_photo_bmi, DIB_RGB_COLORS, SRCCOPY);
        text_box(dc, g_bold, C_WHITE, x, top + PHOTO_H + 4, w - 4, top + PHOTO_H + 18,
                 g_photo_by[0] ? g_photo_by : "autor não informado", TX_LEFT);
        text_box(dc, g_font, C_WHITE, x, top + PHOTO_H + 18, w - 4, top + PHOTO_H + 32, "Foto: planespotters.net", TX_LEFT);
        return;
    }
    fill_rect(dc, x, top, x + PHOTO_W, top + PHOTO_H, C_STEELDK);
    draw_plane_icon(dc, w / 2, top + 40, 45, 3.0, C_STEEL, C_STEEL);
    msg = g_photo_state == PH_LOADING ? "Buscando a foto..." :
          g_photo_state == PH_NOTHING ? "Ninguém publicou uma foto desta aeronave no planespotters.net." :
          g_photo_state == PH_LATER ? "O limite de pedidos de fotos chegou. Tente mais tarde." :
          g_photo_state == PH_ERROR ? "O gateway não respondeu ao pedido da foto." : "";
    SetRect(&rc, x + 8, top + 74, x + PHOTO_W - 8, top + PHOTO_H - 2);
    text_at(dc, g_font, C_WHITE, &rc, msg, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
}

static void draw_facts(HDC dc, int y, int w, const PLANE *p)
{
    char a[64], c2[32];
    int r = w - 6;
    strip(dc, 0, y, w, C_STEEL, "Dados e cifras");
    y += STRIP_H + 4;
    fact(dc, 6, r, &y, "Matrícula", p->reg);
    strcpy(a, p->hex);
    CharUpper(a);
    fact(dc, 6, r, &y, "Hex ICAO", a);
    a[0] = '\0';
    if (p->alt == ALT_GROUND) strcpy(a, "no solo");
    else if (p->alt != NO_VALUE) {
        thousands(c2, p->alt);
        sprintf(a, "%s pés", c2);
    }
    fact(dc, 6, r, &y, "Altitude", a);
    a[0] = '\0';
    if (p->rate != NO_VALUE) {
        thousands(c2, p->rate < 0 ? -p->rate : p->rate);
        if (p->rate > -64 && p->rate < 64) strcpy(a, "nivelado");
        else sprintf(a, "%s %s pés/min", p->rate > 0 ? "sobe" : "desce", c2);
    }
    fact(dc, 6, r, &y, "Vertical", a);
    a[0] = '\0';
    if (p->gs != NO_VALUE) sprintf(a, "%d nós, %d km/h", p->gs, (int)(p->gs * 1.852 + 0.5));
    fact(dc, 6, r, &y, "Velocidade", a);
    a[0] = '\0';
    if (p->track != NO_VALUE) sprintf(a, "%03d°", p->track);
    fact(dc, 6, r, &y, "Rumo", a);
    a[0] = '\0';
    if (p->dist >= 0) sprintf(a, "%.0f km a %03.0f°", p->dist, p->brg);
    fact(dc, 6, r, &y, "Distância", a);
    a[0] = '\0';
    if (p->has_pos) sprintf(a, "%.3f, %.3f", p->lat, p->lon);
    fact(dc, 6, r, &y, "Posição", a);
    fact(dc, 6, r, &y, "Squawk", p->squawk);
    fact(dc, 6, r, &y, "Categoria", p->cat);
    a[0] = '\0';
    if (p->rssi != 0) sprintf(a, "%.1f dBFS", p->rssi);
    fact(dc, 6, r, &y, "Sinal", a);
    a[0] = '\0';
    if (p->seen != NO_VALUE) {
        if (p->seen < 2) strcpy(a, "agora");
        else sprintf(a, "há %d s", p->seen);
    }
    fact(dc, 6, r, &y, "Visto", a);
}

static void paint_article(HWND hwnd)
{
    BUFFER b;
    HDC dc = buffer_begin(hwnd, &b);
    PLANE *p = g_sel[0] ? find_plane(g_sel) : NULL;
    int w = b.w - (g_art_sb.rc.right > g_art_sb.rc.left ? SB_W + 2 : 0);
    fill_rect(dc, 0, 0, b.w, b.h, C_WHITE);
    draw_media(dc, -g_art_sb.pos, w);
    if (p) draw_facts(dc, MEDIA_H - g_art_sb.pos, w, p);
    sb_paint(dc, &g_art_sb);
    if (GetFocus() == hwnd) focus_rect(dc, 1, 1, w - 1, b.h - 1);
    buffer_end(hwnd, &b);
}

static void article_scroll(int delta)
{
    g_art_sb.pos += delta;
    sb_clamp(&g_art_sb);
    InvalidateRect(g_article, NULL, FALSE);
}

static LRESULT CALLBACK article_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int mx = (short)LOWORD(lp), my = (short)HIWORD(lp);
    switch (msg) {
    case WM_PAINT:
        paint_article(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        g_art_sb.page = HIWORD(lp);
        g_art_sb.total = MEDIA_H + FACTS_H;
        if (g_art_sb.total > g_art_sb.page) SetRect(&g_art_sb.rc, LOWORD(lp) - SB_W, 0, LOWORD(lp), HIWORD(lp));
        else SetRectEmpty(&g_art_sb.rc);
        sb_clamp(&g_art_sb);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        SetFocus(hwnd);
        sb_mouse(hwnd, &g_art_sb, msg, mx, my, 18);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
    case WM_TIMER:
        sb_mouse(hwnd, &g_art_sb, msg, mx, my, 18);
        return 0;
    case WM_WHEEL:
        article_scroll((short)HIWORD(wp) > 0 ? -54 : 54);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_UP) article_scroll(-18);
        else if (wp == VK_DOWN) article_scroll(18);
        else if (wp == VK_PRIOR) article_scroll(-g_art_sb.page);
        else if (wp == VK_NEXT) article_scroll(g_art_sb.page);
        else if (wp == VK_HOME) article_scroll(-g_art_sb.total);
        else if (wp == VK_END) article_scroll(g_art_sb.total);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ botões e dicas */

static int button_enabled(int i)
{
    if (i == B_BACK) return g_sel[0] ? g_hpos > 0 : g_hpos >= 0;
    if (i == B_FORWARD) return g_hpos < g_nhistory - 1;
    if (i == B_RESET) return g_query[0] || g_filter != FILTER_ALL;
    return 1;
}

static void update_buttons(void)
{
    InvalidateRect(g_btn[B_BACK].hwnd, NULL, FALSE);
    InvalidateRect(g_btn[B_FORWARD].hwnd, NULL, FALSE);
    InvalidateRect(g_btn[B_RESET].hwnd, NULL, FALSE);
    InvalidateRect(g_btn[B_FILTER].hwnd, NULL, FALSE);
    InvalidateRect(g_btn[B_TOGGLE].hwnd, NULL, FALSE);
}

static void paint_button(HWND hwnd, int i)
{
    BUFFER b;
    HDC dc = buffer_begin(hwnd, &b);
    const BUTTON *bt = &g_btn[i];
    int on = button_enabled(i), hot = on && g_hover == hwnd, focus = GetFocus() == hwnd;
    int down = on && GetCapture() == hwnd && hot, cx = b.w / 2, cy = b.h / 2, k;
    COLORREF fg = !on ? C_OFF : hot ? C_FRAMELT : C_WHITE;
    fill_rect(dc, 0, 0, b.w, b.h, C_BLACK);
    switch (bt->kind) {
    case BK_TEXT:
        text_box(dc, g_font, fg, 0, 0, b.w, b.h, bt->text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        break;
    case BK_BACK:
    case BK_FORWARD:
        circle(dc, cx, cy, 9, on ? (hot ? C_FRAMELT : C_CAPTION) : C_OFF, C_BLACK);
        k = bt->kind == BK_BACK ? 1 : -1;
        fill_rect(dc, cx - 4, cy - 1, cx + 5, cy + 1, on ? C_WHITE : C_LINE);
        arrow(dc, cx - 3 * k, cy, k > 0 ? 2 : 3, on ? C_WHITE : C_LINE);
        break;
    case BK_BOX:
        frame_rect(dc, 0, 0, b.w, b.h, on ? C_CAPTION : C_OFF);
        if (down) fill_rect(dc, 1, 1, b.w - 1, b.h - 1, C_FRAME);
        text_box(dc, g_font, fg, 0, 0, b.w, b.h, bt->text, TX_CENTER);
        break;
    case BK_COMBO:
        fill_rect(dc, 0, 0, b.w, b.h, C_WHITE);
        text_box(dc, g_bold, C_BLACK, 6, 0, b.w - 20, b.h, g_filter_name[g_filter], TX_LEFT);
        fill_rect(dc, b.w - 18, 0, b.w, b.h, C_WHITE);
        fill_rect(dc, b.w - 17, 1, b.w - 1, b.h - 1, hot ? C_FRAME : C_BLACK);
        arrow(dc, b.w - 9, cy, 1, C_WHITE);
        break;
    case BK_TOGGLE:
        for (k = 0; k < 2; k++) {
            int x = cx - 4 + k * 5, j;
            for (j = -4; j <= 4; j++) {
                int off = index_shown() ? abs(j) : 4 - abs(j);
                fill_rect(dc, x + off, cy + j, x + off + 1, cy + j + 1, hot ? C_WHITE : C_FRAMELT);
            }
        }
        break;
    default:                                         /* botões da janela */
        fill_rect(dc, 0, 0, b.w, b.h, down ? C_CAPTION : hot ? C_WHITE : C_TAN);
        if (bt->kind == BK_MIN) fill_rect(dc, 3, b.h - 4, b.w - 4, b.h - 2, C_BLACK);
        else if (bt->kind == BK_MAX) {
            if (IsZoomed(g_main)) {
                frame_rect(dc, 5, 2, b.w - 3, b.h - 5, C_BLACK);
                fill_rect(dc, 5, 2, b.w - 3, 4, C_BLACK);
                fill_rect(dc, 3, 5, b.w - 5, b.h - 2, down ? C_CAPTION : hot ? C_WHITE : C_TAN);
                frame_rect(dc, 3, 5, b.w - 5, b.h - 2, C_BLACK);
                fill_rect(dc, 3, 5, b.w - 5, 7, C_BLACK);
            } else {
                frame_rect(dc, 3, 2, b.w - 3, b.h - 2, C_BLACK);
                fill_rect(dc, 3, 2, b.w - 3, 4, C_BLACK);
            }
        } else
            for (k = 0; k < 7; k++) {
                fill_rect(dc, cx - 4 + k, cy - 3 + k, cx - 2 + k, cy - 2 + k, C_BLACK);
                fill_rect(dc, cx - 4 + k, cy + 3 - k, cx - 2 + k, cy + 4 - k, C_BLACK);
            }
    }
    if (focus) {
        if (bt->kind == BK_COMBO) focus_rect(dc, 2, 2, b.w - 19, b.h - 2);
        else focus_rect(dc, 0, 0, b.w, b.h);
    }
    buffer_end(hwnd, &b);
}

static void open_menu(int i);

static void press_button(int i)
{
    if (!button_enabled(i)) return;
    if (g_btn[i].cmd) PostMessage(g_main, WM_COMMAND, (WPARAM)g_btn[i].cmd, 0);
    else open_menu(i);
}

static LRESULT CALLBACK button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int i = GetWindowLong(hwnd, GWL_ID) - ID_BUTTON;
    RECT rc;
    POINT pt;
    if (i < 0 || i >= NBUTTONS) return DefWindowProc(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_PAINT:
        paint_button(hwnd, i);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
        track_tip(hwnd, g_btn[i].tip ? g_btn[i].tip : "");
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        track_tip(hwnd, "");
        if (!g_btn[i].cmd) {                         /* menus abrem ao apertar, como os de verdade */
            SetFocus(hwnd);
            press_button(i);
            return 0;
        }
        SetCapture(hwnd);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() != hwnd) return 0;
        ReleaseCapture();
        InvalidateRect(hwnd, NULL, FALSE);
        GetClientRect(hwnd, &rc);
        pt.x = (short)LOWORD(lp);
        pt.y = (short)HIWORD(lp);
        if (PtInRect(&rc, pt)) press_button(i);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_SPACE || wp == VK_RETURN || (wp == VK_DOWN && !g_btn[i].cmd)) press_button(i);
        else if ((wp == VK_LEFT || wp == VK_RIGHT) && i <= B_HELP) {
            i = wp == VK_LEFT ? (i + B_HELP) % (B_HELP + 1) : (i + 1) % (B_HELP + 1);
            SetFocus(g_btn[i].hwnd);
        }
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void tip_hide(void)
{
    if (IsWindowVisible(g_tip)) ShowWindow(g_tip, SW_HIDE);
    g_tip_text[0] = '\0';
}

/* chamada a cada movimento do mouse numa janela do programa */
static void track_tip(HWND hwnd, const char *text)
{
    if (g_hover != hwnd) {
        HWND old = g_hover;
        g_hover = hwnd;
        if (old) InvalidateRect(old, NULL, FALSE);
        if (GetDlgCtrlID(hwnd) >= ID_BUTTON) InvalidateRect(hwnd, NULL, FALSE);
        SetTimer(g_main, TIMER_HOVER, 100, NULL);
    }
    if (g_tip_for == hwnd && !strcmp(text, g_tip_next)) return;
    g_tip_for = hwnd;
    copyz(g_tip_next, text, sizeof(g_tip_next));
    g_tip_since = GetTickCount();
    tip_hide();
}

/* caixinha cinza com a seta no canto */
static void tip_show(void)
{
    RECT rc;
    POINT pt;
    HDC dc;
    HGDIOBJ old;
    int w, h, sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    copyz(g_tip_text, g_tip_next, sizeof(g_tip_text));
    dc = GetDC(g_tip);
    old = SelectObject(dc, g_font);
    SetRect(&rc, 0, 0, 200, 0);
    DrawText(dc, g_tip_text, -1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(g_tip, dc);
    w = rc.right + 28;
    h = rc.bottom + 8;
    GetCursorPos(&pt);
    pt.x += 8;
    pt.y += 20;
    if (pt.x + w > sw) pt.x = sw - w;
    if (pt.y + h > sh) pt.y -= h + 28;
    SetWindowPos(g_tip, HWND_TOPMOST, pt.x, pt.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_tip, NULL, FALSE);
}

static void hover_tick(void)
{
    POINT pt;
    GetCursorPos(&pt);
    if (!g_hover || WindowFromPoint(pt) != g_hover) {
        HWND old = g_hover;
        g_hover = NULL;
        g_tip_for = NULL;
        g_tip_next[0] = '\0';
        tip_hide();
        KillTimer(g_main, TIMER_HOVER);
        if (old) InvalidateRect(old, NULL, FALSE);
        return;
    }
    if (g_tip_next[0] && !g_tip_text[0] && g_active && GetTickCount() - g_tip_since > 600 &&
        GetTickCount() - g_tip_since < 6000) tip_show();
    else if (g_tip_text[0] && GetTickCount() - g_tip_since > 6000) tip_hide();
}

static LRESULT CALLBACK tip_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    BUFFER b;
    HDC dc;
    int i;
    if (msg == WM_ERASEBKGND) return 1;
    if (msg != WM_PAINT) return DefWindowProc(hwnd, msg, wp, lp);
    dc = buffer_begin(hwnd, &b);
    fill_rect(dc, 0, 0, b.w, b.h, C_GHOST);
    fill_rect(dc, 0, 0, 16, b.h, C_CAPTION);
    for (i = 0; i < 6; i++) {
        fill_rect(dc, 4, 4 + i, 10 - i, 5 + i, C_BLACK);
        fill_rect(dc, 5 + i, 5 + i, 7 + i, 6 + i, C_BLACK);
    }
    frame_rect(dc, 0, 0, b.w, b.h, C_BLACK);
    text_box(dc, g_font, C_BLACK, 22, 4, b.w - 4, b.h, g_tip_text, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    buffer_end(hwnd, &b);
    return 0;
}

/* ------------------------------------------------------------------ menus */

/* menus pretos desenhados pelo programa; o texto vai em itemData, com a tecla depois do TAB */
#define ITEM(menu, id, text, on) AppendMenu(menu, MF_OWNERDRAW | ((on) ? MF_CHECKED : 0), (UINT)(id), (LPCTSTR)(text))
#define RULE(menu) AppendMenu(menu, MF_OWNERDRAW | MF_SEPARATOR, 0, (LPCTSTR)"")

static const char *g_sort_text[NCOLS] = {
    "&Voo", "&Tipo", "&Altitude", "V&elocidade", "&Distância", "&Squawk"
};

static HMENU make_menu(int which)
{
    HMENU m = CreatePopupMenu();
    int i;
    switch (which) {
    case B_FILE:
        ITEM(m, CMD_REFRESH, "&Atualizar agora\tF5", 0);
        ITEM(m, CMD_FIND, "&Localizar...\tF3", 0);
        RULE(m);
        ITEM(m, CMD_EXIT, "&Sair\tAlt+F4", 0);
        break;
    case B_VIEW:
        ITEM(m, CMD_ZOOMIN, "&Aproximar\t+", 0);
        ITEM(m, CMD_ZOOMOUT, "A&fastar\t-", 0);
        RULE(m);
        ITEM(m, CMD_TRAILS, "&Rastros\tR", g_trails);
        ITEM(m, CMD_LABELS, "Ró&tulos dos voos\tT", g_labels);
        ITEM(m, CMD_PLACES, "&Cidades\tC", g_places_on);
        ITEM(m, CMD_ALERTS, "Avis&os de emergência e raros\tV", g_alerts);
        RULE(m);
        ITEM(m, CMD_INDEX, "&Localizador\tL", index_shown());
        ITEM(m, CMD_ARTICLE, "Arti&go da aeronave\tG", g_article_on);
        ITEM(m, CMD_ALERTGO, "Abrir o avi&so da tela\tA", 0);
        ITEM(m, CMD_DESELECT, "Li&mpar seleção\tEsc", 0);
        break;
    case B_SORT:
        for (i = 0; i < NCOLS; i++) ITEM(m, CMD_SORT + i, g_sort_text[i], g_sort == i);
        RULE(m);
        ITEM(m, CMD_SORT + NCOLS, "&Ordem decrescente", g_sort_desc);
        break;
    case B_HELP:
        ITEM(m, CMD_ABOUT, "&Sobre o Radar 98...\tF1", 0);
        break;
    case B_FILTER:
        for (i = 0; i < NFILTERS; i++) ITEM(m, CMD_FILTER + i, g_filter_name[i], g_filter == i);
        break;
    }
    return m;
}

static void open_menu(int i)
{
    HMENU m = make_menu(i);
    RECT rc;
    tip_hide();
    GetWindowRect(g_btn[i].hwnd, &rc);
    TrackPopupMenu(m, TPM_LEFTALIGN | TPM_LEFTBUTTON, rc.left, rc.bottom, 0, g_main, NULL);
    DestroyMenu(m);
    g_hover = NULL;
    InvalidateRect(g_btn[i].hwnd, NULL, FALSE);
}

static void split_item(const char *text, char *label, char *key)
{
    const char *tab = strchr(text, '\t');
    copyz(label, text, 64);
    key[0] = '\0';
    if (!tab) return;
    label[tab - text] = '\0';
    copyz(key, tab + 1, 16);
}

static void measure_item(MEASUREITEMSTRUCT *mi)
{
    char label[64], key[16];
    HDC dc = GetDC(g_main);
    if (!mi->itemID) {
        mi->itemHeight = 7;
        mi->itemWidth = 20;
    } else {
        split_item((const char *)mi->itemData, label, key);
        mi->itemHeight = 19;
        mi->itemWidth = (UINT)(text_width(dc, g_font, label) + (key[0] ? text_width(dc, g_font, key) + 24 : 0) + 30);
    }
    ReleaseDC(g_main, dc);
}

static void draw_item(const DRAWITEMSTRUCT *di)
{
    char label[64], key[16];
    HDC dc = di->hDC;
    RECT rc = di->rcItem;
    int hot = (di->itemState & ODS_SELECTED) != 0;
    use_palette(dc);
    SetBkMode(dc, TRANSPARENT);
    fill_rect(dc, rc.left, rc.top, rc.right, rc.bottom, hot && di->itemID ? C_FRAME : C_BLACK);
    if (!di->itemID) {
        fill_rect(dc, rc.left + 4, rc.top + 3, rc.right - 4, rc.top + 4, C_LINE);
        return;
    }
    split_item((const char *)di->itemData, label, key);
    if (di->itemState & ODS_CHECKED) {
        frame_rect(dc, rc.left + 6, rc.top + 5, rc.left + 15, rc.top + 14, C_GOLD);
        fill_rect(dc, rc.left + 8, rc.top + 7, rc.left + 13, rc.top + 12, C_GOLD);
    }
    text_box(dc, g_font, C_WHITE, rc.left + 22, rc.top, rc.right - 6, rc.bottom, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (key[0]) text_box(dc, g_font, hot ? C_WHITE : C_CAPTION, rc.left + 22, rc.top, rc.right - 8, rc.bottom, key, TX_RIGHT);
}

/* letra sublinhada em menu desenhado pelo programa */
static LRESULT menu_char(HMENU menu, int ch)
{
    MENUITEMINFO mi;
    int i, n = GetMenuItemCount(menu);
    const char *amp;
    ch = (int)CharUpper((LPSTR)(ch & 0xFF)) & 0xFF;
    for (i = 0; i < n; i++) {
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        mi.fMask = MIIM_DATA | MIIM_ID;
        if (!GetMenuItemInfo(menu, (UINT)i, TRUE, &mi) || !mi.wID || !mi.dwItemData) continue;
        amp = strchr((const char *)mi.dwItemData, '&');
        if (amp && ((int)CharUpper((LPSTR)(amp[1] & 0xFF)) & 0xFF) == ch) return MAKELRESULT(i, 2);   /* executa */
    }
    return 0;
}

/* ------------------------------------------------------------------ sobre */

#define ABOUT_W 392
#define ABOUT_H 268

static LRESULT CALLBACK about_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    BUFFER b;
    HDC dc;
    RECT rc;
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = buffer_begin(hwnd, &b);
        fill_rect(dc, 0, 0, b.w, b.h, C_BLACK);
        frame_rect(dc, 0, 0, b.w, b.h, C_WHITE);
        SetTextCharacterExtra(dc, 3);
        text_xy(dc, g_font, C_CAPTION, 14, 6, "SOBRE O RADAR 98");
        SetTextCharacterExtra(dc, 0);
        text_box(dc, g_bold, C_WHITE, b.w - 24, 4, b.w - 6, 20, "×", TX_CENTER);
        fill_rect(dc, 1, 23, b.w - 1, 24, C_LINE);
        tile(dc, 14, 38, 104, 118, 0);
        tile(dc, 104, 78, 134, 118, 1);
        text_box(dc, g_title, C_WHITE, 148, 36, b.w - 10, 70, "Radar 98", TX_LEFT);
        text_box(dc, g_font, C_GOLD, 148, 72, b.w - 10, 88, "versão " APP_VERSION, TX_LEFT);
        text_box(dc, g_font, C_GHOST, 148, 90, b.w - 10, 120, "Radar de aviões ADS-B para\n" APP_SYSTEM,
                 DT_LEFT | DT_NOPREFIX);
        text_box(dc, g_font, C_GHOST, 14, 130, b.w - 14, 208,
                 "Dados do receptor de Franca/SP: radar.meulab.fun (tar1090) e adsb.meulab.fun, pelo gateway radar98.py.\n"
                 "Fotos: planespotters.net. Os direitos são dos fotógrafos, cujo nome aparece com a foto.\n"
                 "Avisa quando aparece um avião em emergência (7500, 7600, 7700) ou raro.",
                 DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        text_box(dc, g_font, C_CAPTION, 14, 212, b.w - 14, 228, APP_COMPILER, TX_LEFT);
        text_box(dc, g_bold, C_WHITE, 14, 238, b.w - 100, 256, "© Copyright Eliel9012 2026", TX_LEFT);
        frame_rect(dc, b.w - 84, 236, b.w - 14, 256, C_CAPTION);
        text_box(dc, g_font, C_WHITE, b.w - 84, 236, b.w - 14, 256, "OK", TX_CENTER);
        focus_rect(dc, b.w - 81, 239, b.w - 17, 253);
        buffer_end(hwnd, &b);
        return 0;
    case WM_NCHITTEST:
        GetWindowRect(hwnd, &rc);
        if ((short)HIWORD(lp) < rc.top + 23 && (short)LOWORD(lp) < rc.right - 26) return HTCAPTION;
        return HTCLIENT;
    case WM_LBUTTONUP:
        if ((short)HIWORD(lp) < 23 || ((short)HIWORD(lp) >= 236 && (short)LOWORD(lp) >= ABOUT_W - 84))
            PostMessage(hwnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_SPACE) PostMessage(hwnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_CLOSE:
        EnableWindow(g_main, TRUE);                  /* antes de destruir, para o foco voltar */
        DestroyWindow(hwnd);
        g_about = NULL;
        SetFocus(g_scope);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void about(void)
{
    RECT rc;
    if (g_about) return;
    tip_hide();
    GetWindowRect(g_main, &rc);
    g_about = CreateWindowEx(0, "Radar98About", "Sobre o Radar 98", WS_POPUP | WS_VISIBLE,
                             (rc.left + rc.right - ABOUT_W) / 2, (rc.top + rc.bottom - ABOUT_H) / 2, ABOUT_W, ABOUT_H,
                             g_main, NULL, g_inst, NULL);
    if (g_about) EnableWindow(g_main, FALSE);
}

/* ------------------------------------------------------------------ janela principal */

static void place(HWND hwnd, int l, int t, int r, int b, int show)
{
    RECT old;
    if (show && r > l && b > t) {
        GetWindowRect(hwnd, &old);
        MapWindowPoints(NULL, GetParent(hwnd), (POINT *)&old, 2);
        if (old.left != l || old.top != t || old.right != r || old.bottom != b) {
            /* o conteúdo depende do tamanho: nada dos pontos antigos serve */
            SetWindowPos(hwnd, NULL, l, t, r - l, b - t, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
            InvalidateRect(hwnd, NULL, TRUE);
        }
        ShowWindow(hwnd, SW_SHOWNA);
    } else {
        if (GetFocus() == hwnd) SetFocus(g_scope);
        ShowWindow(hwnd, SW_HIDE);
    }
}

static void layout(void)
{
    RECT rc;
    HDC dc;
    static int last_index = -1;
    int w, h, i, x, y, tw, top, bottom, index, art, left, artl;
    GetClientRect(g_main, &rc);
    w = rc.right;
    h = rc.bottom;
    if (w < 100 || h < 100) return;
    index = index_shown();
    art = article_shown();
    if (index != last_index) {                       /* a seta dupla aponta para o outro lado */
        last_index = index;
        InvalidateRect(g_btn[B_TOGGLE].hwnd, NULL, FALSE);
    }
    top = EDGE + CAP_H + NAV_H;
    bottom = h - EDGE - FOOT_H;

    /* botões da janela e barra de navegação */
    place(g_btn[B_CLOSE].hwnd, w - EDGE - 18, EDGE + 1, w - EDGE - 2, EDGE + 15, 1);
    place(g_btn[B_MAX].hwnd, w - EDGE - 36, EDGE + 1, w - EDGE - 20, EDGE + 15, 1);
    place(g_btn[B_MIN].hwnd, w - EDGE - 53, EDGE + 1, w - EDGE - 37, EDGE + 15, 1);
    dc = GetDC(g_main);
    y = EDGE + CAP_H + 5;
    x = EDGE + 10 + text_width(dc, g_font, "Localizar") + 8;
    place(g_find, x + 3, y + 3, EDGE + INDEX_W, y + 18, 1);
    x = EDGE + INDEX_W + 8;
    for (i = B_HOME; i <= B_HELP; i++) {
        char plain[24], *amp;
        copyz(plain, g_btn[i].text, sizeof(plain));
        if ((amp = strchr(plain, '&')) != NULL) memmove(amp, amp + 1, strlen(amp));
        tw = g_btn[i].kind == BK_TEXT ? text_width(dc, g_font, plain) + 10 : 24;
        place(g_btn[i].hwnd, x, y - 1, x + tw, y + 20, 1);
        x += tw + (w < 760 ? 5 : 12);
    }
    ReleaseDC(g_main, dc);

    /* localizador */
    left = EDGE + (index ? INDEX_W : INDEX_SLIM) + 6;
    place(g_btn[B_TOGGLE].hwnd, EDGE + 2, top + 2, EDGE + 20, top + 18, 1);
    place(g_btn[B_FILTER].hwnd, EDGE + 2, top + 22, EDGE + INDEX_W, top + 43, index);
    place(g_list, EDGE, top + 50, EDGE + INDEX_W, bottom - 48, index);
    place(g_btn[B_REFRESH].hwnd, EDGE + INDEX_W - 188, bottom - 42, EDGE + INDEX_W - 92, bottom - 24, index);
    place(g_btn[B_RESET].hwnd, EDGE + INDEX_W - 86, bottom - 42, EDGE + INDEX_W, bottom - 24, index);

    /* página: título do artigo em cima, mapa e coluna do artigo embaixo */
    artl = w - EDGE - ART_W;
    place(g_head, left, top, w - EDGE, top + HEAD_H, art);
    place(g_article, artl, top + HEAD_H, w - EDGE, bottom, art);
    place(g_scope, left, art ? top + HEAD_H : top, art ? artl - 4 : w - EDGE, bottom, 1);
    InvalidateRect(g_main, NULL, FALSE);
}

static void paint_main(HWND hwnd)
{
    BUFFER b;
    HDC dc = buffer_begin(hwnd, &b);
    int i, x, index = index_shown(), top = EDGE + CAP_H + NAV_H, bottom = b.h - EDGE - FOOT_H, y = EDGE + CAP_H;
    char buf[240], host[160];
    RECT rc;
    fill_rect(dc, 0, 0, b.w, b.h, C_BLACK);
    if (!IsZoomed(hwnd)) frame_rect(dc, 0, 0, b.w, b.h, C_CAPTION);

    /* título espaçado, como nos programas da época */
    DrawIconEx(dc, EDGE + 3, EDGE + 1, g_icon_small, 16, 16, 0, NULL, DI_NORMAL);
    SetTextCharacterExtra(dc, 3);
    text_box(dc, g_font, g_active ? C_CAPTION : C_OFF, EDGE + 24, EDGE, b.w - 70, EDGE + 17, "RADAR 98  ATLAS DO CÉU AO VIVO", TX_CENTER);
    SetTextCharacterExtra(dc, 0);

    /* barra de navegação: fio com um tracinho antes de cada item */
    fill_rect(dc, EDGE + 2, y - 1, b.w - EDGE - 2, y, C_LINE);
    fill_rect(dc, EDGE + 2, y, EDGE + 3, y + 7, C_LINE);
    GetWindowRect(g_find, &rc);                      /* a caixa branca em volta do campo centraliza o texto */
    MapWindowPoints(NULL, hwnd, (POINT *)&rc, 2);
    fill_rect(dc, rc.left - 3, rc.top - 2, rc.right, rc.bottom, C_WHITE);
    text_box(dc, g_font, C_WHITE, EDGE + 10, y + 5, EDGE + 80, y + 24, "&Localizar", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    for (i = B_HOME; i <= B_HELP; i++) {
        GetWindowRect(g_btn[i].hwnd, &rc);
        MapWindowPoints(NULL, hwnd, (POINT *)&rc, 2);
        x = rc.left - (b.w < 760 ? 3 : 6);
        fill_rect(dc, x, y, x + 1, y + 7, C_LINE);
        if (i == B_HELP) {
            x = rc.right + (b.w < 760 ? 2 : 6);
            fill_rect(dc, x, y, x + 1, y + 7, C_LINE);
        }
    }

    if (index) {
        text_box(dc, g_font, C_WHITE, EDGE + 24, top + 2, EDGE + INDEX_W, top + 18, "Escolha o &tipo de informação:",
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        text_box(dc, g_head_font, C_LINE, EDGE, bottom - 20, EDGE + INDEX_W, bottom - 2, "Localizador", TX_RIGHT | DT_NOCLIP);
    }
    if (article_shown())
        fill_rect(dc, EDGE + (index ? INDEX_W : INDEX_SLIM) + 6, top + HEAD_H, b.w - EDGE, bottom, C_WHITE);

    /* linha de estado */
    if (g_status[0]) copyz(buf, g_status, sizeof(buf));
    else {
        sprintf(buf, "%d aeronaves no ar", g_nplanes);
        if (g_unique) sprintf(buf + strlen(buf), "; %d únicas hoje", g_unique);
        if (g_maxrange) sprintf(buf + strlen(buf), "; alcance máximo hoje %d km", (int)(g_maxrange * 1.852 + 0.5));
        sprintf(buf + strlen(buf), "; atualizado às %s", g_updated);
    }
    y = bottom + 1;
    fill_rect(dc, EDGE + 4, y + 5, EDGE + 12, y + 13,
              g_error == 1 ? C_RED : g_error ? C_AMBER : g_updated[0] ? C_GREEN : C_LINE);
    sprintf(host, "%s:%d, a cada %d s", g_host, g_port, g_refresh);
    x = b.w - EDGE - 8 - text_width(dc, g_font, host);
    if (x > EDGE + 18 + text_width(dc, g_font, buf) + 20)          /* só se sobrar lugar */
        text_box(dc, g_font, C_LINE, x, y, b.w - EDGE, y + FOOT_H, host, TX_LEFT | DT_NOCLIP);
    text_box(dc, g_font, g_error ? C_AMBER : C_GHOST, EDGE + 18, y, b.w - EDGE - 4, y + FOOT_H, buf, TX_LEFT);
    buffer_end(hwnd, &b);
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
    PUT("Index", g_index_on);
    PUT("Article", g_article_on);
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
    g_index_on = GetPrivateProfileInt("Radar98", "Index", g_index_on, g_ini) != 0;
    g_article_on = GetPrivateProfileInt("Radar98", "Article", g_article_on, g_ini) != 0;
    g_sort = GetPrivateProfileInt("Radar98", "Sort", g_sort, g_ini);
    if (g_sort < 0 || g_sort >= NCOLS) g_sort = COL_DIST;
    g_sort_desc = GetPrivateProfileInt("Radar98", "SortDesc", 0, g_ini) != 0;
    g_win_w = GetPrivateProfileInt("Radar98", "Width", g_win_w, g_ini);
    g_win_h = GetPrivateProfileInt("Radar98", "Height", g_win_h, g_ini);
}

static void reset_search(void)
{
    g_filter = FILTER_ALL;
    SetWindowText(g_find, "");                       /* EN_CHANGE refaz a lista */
    fill_list();
    update_buttons();
}

static void show_index(int on)
{
    if (client_width() < NARROW_W && article_wanted()) {
        g_peek = on;
        if (on) g_index_on = 1;
    } else g_index_on = on;
    layout();
    invalidate_panels();
}

static void command(int id)
{
    if (id >= CMD_SORT && id < CMD_SORT + NCOLS) {
        if (g_sort != id - CMD_SORT) sort_by(id - CMD_SORT);
        return;
    }
    if (id >= CMD_FILTER && id < CMD_FILTER + NFILTERS) {
        g_filter = id - CMD_FILTER;
        g_list_sb.pos = 0;
        fill_list();
        update_buttons();
        return;
    }
    switch (id) {
    case CMD_REFRESH:  SetEvent(g_wake); break;
    case CMD_EXIT:     PostMessage(g_main, WM_CLOSE, 0, 0); break;
    case CMD_ZOOMIN:   zoom(-1); break;
    case CMD_ZOOMOUT:  zoom(1); break;
    case CMD_TRAILS:   g_trails = !g_trails; break;
    case CMD_LABELS:   g_labels = !g_labels; break;
    case CMD_PLACES:   g_places_on = !g_places_on; g_base_ok = 0; break;
    case CMD_ALERTS:
        g_alerts = !g_alerts;
        if (!g_alerts) {
            g_nqueue = 0;
            KillTimer(g_main, TIMER_ALERT);
        }
        break;
    case CMD_DESELECT: if (g_sel[0]) select_plane("", 0); break;
    case CMD_ABOUT:    about(); return;
    case CMD_FIND:
        SetFocus(g_find);
        SendMessage(g_find, EM_SETSEL, 0, -1);
        if (!index_shown()) show_index(1);
        return;
    case CMD_HOME:     go_home(1); SetFocus(g_scope); break;
    case CMD_BACK:     history_go(-1); break;
    case CMD_FORWARD:  history_go(1); break;
    case CMD_INDEX:    show_index(!index_shown()); break;
    case CMD_ARTICLE:  g_article_on = !g_article_on; layout(); invalidate_panels(); break;
    case CMD_ALERTGO:  alert_open(); break;
    case CMD_RESET:    reset_search(); break;
    case CMD_MIN:      ShowWindow(g_main, SW_MINIMIZE); break;
    case CMD_MAX:      ShowWindow(g_main, IsZoomed(g_main) ? SW_RESTORE : SW_MAXIMIZE); break;
    case CMD_SORT + NCOLS: sort_by(g_sort); break;
    }
    InvalidateRect(g_scope, NULL, FALSE);
}

static void create_children(HWND hwnd)
{
    int i;
#define MAKE_BUTTON(tab) (g_btn[i].hwnd = CreateWindowEx(0, "Radar98Button", "", WS_CHILD | (tab), 0, 0, 10, 10, hwnd, \
                                                         (HMENU)(ID_BUTTON + i), g_inst, NULL))
    /* a ordem de criação é a ordem do Tab */
    g_find = CreateWindowEx(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10,
                            hwnd, (HMENU)ID_FIND, g_inst, NULL);
    SendMessage(g_find, WM_SETFONT, (WPARAM)g_font, 0);
    SendMessage(g_find, EM_LIMITTEXT, sizeof(g_query) - 1, 0);
    for (i = B_HOME; i <= B_FILTER; i++) MAKE_BUTTON(WS_TABSTOP);
    g_list = CreateWindowEx(0, "Radar98List", "", WS_CHILD | WS_TABSTOP, 0, 0, 10, 10, hwnd, NULL, g_inst, NULL);
    for (i = B_REFRESH; i <= B_RESET; i++) MAKE_BUTTON(WS_TABSTOP);
    g_scope = CreateWindowEx(0, "Radar98Scope", "", WS_CHILD | WS_TABSTOP, 0, 0, 10, 10, hwnd, NULL, g_inst, NULL);
    g_article = CreateWindowEx(0, "Radar98Article", "", WS_CHILD | WS_TABSTOP, 0, 0, 10, 10, hwnd, NULL, g_inst, NULL);
    g_head = CreateWindowEx(0, "Radar98Head", "", WS_CHILD, 0, 0, 10, 10, hwnd, NULL, g_inst, NULL);
    for (i = B_MIN; i <= B_CLOSE; i++) MAKE_BUTTON(0);
#undef MAKE_BUTTON
    g_tip = CreateWindowEx(WS_EX_TOOLWINDOW, "Radar98Tip", "", WS_POPUP, 0, 0, 10, 10, hwnd, NULL, g_inst, NULL);
    g_list_sb.grab = g_art_sb.grab = -1;
}

/* sem moldura do sistema: a borda e o título são da área cliente */
static LRESULT hit_test(HWND hwnd, int sx, int sy)
{
    RECT rc;
    int x, y, w, h, l, r, t, b;
    GetWindowRect(hwnd, &rc);
    x = sx - rc.left;
    y = sy - rc.top;
    w = rc.right - rc.left;
    h = rc.bottom - rc.top;
    if (!IsZoomed(hwnd) && (x < EDGE || y < EDGE || x >= w - EDGE || y >= h - EDGE)) {
        l = x < 14;
        r = x >= w - 14;
        t = y < 14;
        b = y >= h - 14;
        if (t && l) return HTTOPLEFT;
        if (t && r) return HTTOPRIGHT;
        if (b && l) return HTBOTTOMLEFT;
        if (b && r) return HTBOTTOMRIGHT;
        return x < EDGE ? HTLEFT : x >= w - EDGE ? HTRIGHT : y < EDGE ? HTTOP : HTBOTTOM;
    }
    if (y < EDGE + CAP_H - 1) return x < EDGE + 20 ? HTSYSMENU : HTCAPTION;
    return HTCLIENT;
}

static void system_menu(int x, int y)
{
    HMENU m = GetSystemMenu(g_main, FALSE);
    int cmd, zoomed = IsZoomed(g_main);
    EnableMenuItem(m, SC_RESTORE, zoomed ? MF_ENABLED : MF_GRAYED);
    EnableMenuItem(m, SC_MOVE, zoomed ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(m, SC_SIZE, zoomed ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(m, SC_MAXIMIZE, zoomed ? MF_GRAYED : MF_ENABLED);
    cmd = TrackPopupMenu(m, TPM_LEFTALIGN | TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_main, NULL);
    if (cmd) PostMessage(g_main, WM_SYSCOMMAND, (WPARAM)cmd, 0);
}

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    static HWND last_focus = NULL;
    MINMAXINFO *mm;
    RECT rc;
    switch (msg) {
    case WM_CREATE:
        g_main = hwnd;
        create_children(hwnd);
        layout();
        return 0;
    case WM_NCCALCSIZE:
    case WM_NCPAINT:
        return 0;
    case WM_NCACTIVATE:
        g_active = wp != 0;
        if (!g_active) tip_hide();
        SetRect(&rc, 0, 0, 4000, EDGE + CAP_H);
        InvalidateRect(hwnd, &rc, FALSE);
        return TRUE;
    case WM_NCHITTEST:
        return hit_test(hwnd, (short)LOWORD(lp), (short)HIWORD(lp));
    case WM_NCLBUTTONDOWN:
        if (wp != HTSYSMENU) break;
        GetWindowRect(hwnd, &rc);
        system_menu(rc.left + EDGE, rc.top + EDGE + CAP_H);
        return 0;
    case WM_NCLBUTTONDBLCLK:
        if (wp == HTCAPTION) command(CMD_MAX);
        return 0;
    case WM_NCRBUTTONUP:
        if (wp == HTCAPTION || wp == HTSYSMENU) system_menu((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) last_focus = GetFocus();
        break;
    case WM_SETFOCUS:
        SetFocus(last_focus && IsWindow(last_focus) && IsWindowVisible(last_focus) ? last_focus : g_scope);
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_KEYMENU && lp != ' ') {  /* Alt ou F10: foco na barra de navegação */
            if (!lp) SetFocus(GetDlgCtrlID(GetFocus()) >= ID_BUTTON ? g_scope : g_btn[B_FILE].hwnd);
            return 0;
        }
        if ((wp & 0xFFF0) == SC_KEYMENU) {
            GetWindowRect(hwnd, &rc);
            system_menu(rc.left + EDGE, rc.top + EDGE + CAP_H);
            return 0;
        }
        break;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) layout();
        return 0;
    case WM_GETMINMAXINFO:
        mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = 600;
        mm->ptMinTrackSize.y = 400;
        if (SystemParametersInfo(SPI_GETWORKAREA, 0, &rc, 0)) {   /* maximizar sem cobrir a barra de tarefas */
            mm->ptMaxPosition.x = rc.left;
            mm->ptMaxPosition.y = rc.top;
            mm->ptMaxSize.x = rc.right - rc.left;
            mm->ptMaxSize.y = rc.bottom - rc.top;
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint_main(hwnd);
        return 0;
    case WM_QUERYNEWPALETTE:
        if (!g_pal) return FALSE;
        InvalidateRect(hwnd, NULL, FALSE);
        invalidate_panels();
        return TRUE;
    case WM_PALETTECHANGED:
        if (g_pal && (HWND)wp != hwnd && !IsChild(hwnd, (HWND)wp))
            RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
        return 0;
    case WM_DISPLAYCHANGE:
        if (g_base) DeleteObject(g_base);
        g_base = NULL;
        palette_changed();
        return 0;
    case WM_MEASUREITEM:
        measure_item((MEASUREITEMSTRUCT *)lp);
        return TRUE;
    case WM_DRAWITEM:
        draw_item((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_MENUCHAR:
        return menu_char((HMENU)lp, LOWORD(wp));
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
        else if (wp == TIMER_HOVER) hover_tick();
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == ID_FIND) {
            if (HIWORD(wp) == EN_CHANGE) {
                GetWindowText(g_find, g_query, sizeof(g_query));
                CharLower(g_query);
                g_list_sb.pos = 0;
                fill_list();
                update_buttons();
            }
        } else command(LOWORD(wp));
        return 0;
    case WM_DESTROY:
        save_config();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* Janela inicial cabe na tela: no máximo 90% da área útil, centralizada; em 640x480 usa a área útil toda. */
static void fit_window(int *x, int *y, int *w, int *h)
{
    RECT wa;
    int aw, ah, pct;

    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) {
        wa.left = wa.top = 0;
        wa.right = GetSystemMetrics(SM_CXSCREEN);
        wa.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    aw = wa.right - wa.left;
    ah = wa.bottom - wa.top;
    pct = aw < 760 ? 100 : 90;
    if (*w > aw * pct / 100) *w = aw * pct / 100;
    if (*h > ah * pct / 100) *h = ah * pct / 100;
    if (*w < 600) *w = 600;
    if (*h < 400) *h = 400;
    *x = wa.left + (aw - *w) / 2;
    *y = wa.top + (ah - *h) / 2;
}

/* ------------------------------------------------------------------ teclado */

static int shortcut(WPARAM key)
{
    switch (key) {
    case VK_ADD:
    case 0xBB:        return CMD_ZOOMIN;             /* tecla = / + */
    case VK_SUBTRACT:
    case 0xBD:        return CMD_ZOOMOUT;            /* tecla - */
    case 'R':         return CMD_TRAILS;
    case 'T':         return CMD_LABELS;
    case 'C':         return CMD_PLACES;
    case 'V':         return CMD_ALERTS;
    case 'L':         return CMD_INDEX;
    case 'G':         return CMD_ARTICLE;
    case 'A':         return CMD_ALERTGO;
    case VK_BACK:     return CMD_BACK;
    }
    return 0;
}

/* devolve 1 se a tecla foi tratada; nada aqui vale com o "Sobre" aberto */
static int translate_key(const MSG *m)
{
    int typing = m->hwnd == g_find, ctrl = GetKeyState(VK_CONTROL) < 0, id;
    HWND next;
    if (g_about) return 0;
    if (m->message == WM_SYSKEYDOWN && (m->wParam == VK_LEFT || m->wParam == VK_RIGHT)) {
        command(m->wParam == VK_LEFT ? CMD_BACK : CMD_FORWARD);
        return 1;
    }
    if (m->message == WM_SYSCHAR) {
        switch ((int)CharLower((LPSTR)(m->wParam & 0xFF)) & 0xFF) {
        case 'l': command(CMD_FIND); return 1;
        case 'i': command(CMD_HOME); return 1;
        case 'a': SetFocus(g_btn[B_FILE].hwnd); open_menu(B_FILE); return 1;
        case 'e': SetFocus(g_btn[B_VIEW].hwnd); open_menu(B_VIEW); return 1;
        case 'c': SetFocus(g_btn[B_SORT].hwnd); open_menu(B_SORT); return 1;
        case 'j': SetFocus(g_btn[B_HELP].hwnd); open_menu(B_HELP); return 1;
        case 't':
            if (!index_shown()) show_index(1);
            SetFocus(g_btn[B_FILTER].hwnd);
            open_menu(B_FILTER);
            return 1;
        }
        return 0;
    }
    if (m->message != WM_KEYDOWN) return 0;
    switch (m->wParam) {
    case VK_TAB:
        next = GetNextDlgTabItem(g_main, GetFocus(), GetKeyState(VK_SHIFT) < 0);
        if (next) {
            SetFocus(next);
            if (next == g_find) SendMessage(g_find, EM_SETSEL, 0, -1);
        }
        return 1;
    case VK_F1: command(CMD_ABOUT); return 1;
    case VK_F3: command(CMD_FIND); return 1;
    case VK_F5: command(CMD_REFRESH); return 1;
    case VK_ESCAPE:
        if (typing && g_query[0]) SetWindowText(g_find, "");
        else command(CMD_DESELECT);
        return 1;
    case VK_RETURN:
        if (!typing) return 0;
        if (g_nrows) select_plane(g_planes[g_order[0]].hex, 0);
        return 1;
    case VK_DOWN:
        if (!typing || !index_shown()) return 0;
        SetFocus(g_list);
        if (selected_row() < 0) step_selection(1, 1);
        return 1;
    }
    if (ctrl && m->wParam == 'F') {
        command(CMD_FIND);
        return 1;
    }
    if (typing || ctrl || (id = shortcut(m->wParam)) == 0) return 0;
    command(id);
    return 1;
}

static void register_class(const char *name, WNDPROC proc, UINT style, HICON icon)
{
    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = proc;
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = icon;
    wc.style = style;
    wc.lpszClassName = name;
    RegisterClass(&wc);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WSADATA wsa;
    MSG m;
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
    make_ramp();
    make_palette();
    g_font = make_font(-11, FW_NORMAL, "Tahoma", "MS Sans Serif");
    g_bold = make_font(-11, FW_BOLD, "Tahoma", "MS Sans Serif");
    g_head_font = make_font(-11, FW_BOLD, "Verdana", "MS Sans Serif");
    g_title = make_font(-27, FW_NORMAL, "Georgia", "Times New Roman");
    g_word = make_font(-22, FW_NORMAL, "Georgia", "Times New Roman");
    g_ghost = make_font(-48, FW_NORMAL, "Verdana", "Arial");
    g_small = make_font(-9, FW_NORMAL, "Small Fonts", "Small Fonts");
    g_icon = LoadIcon(inst, MAKEINTRESOURCE(1));
    g_icon_small = (HICON)LoadImage(inst, MAKEINTRESOURCE(1), IMAGE_ICON, 16, 16, 0);

    register_class("Radar98Scope", scope_proc, CS_DBLCLKS, NULL);
    register_class("Radar98List", list_proc, CS_DBLCLKS, NULL);
    register_class("Radar98Article", article_proc, CS_DBLCLKS, NULL);
    register_class("Radar98Head", head_proc, 0, NULL);
    register_class("Radar98Button", button_proc, CS_DBLCLKS, NULL);
    register_class("Radar98Tip", tip_proc, 0, NULL);
    register_class("Radar98About", about_proc, 0, g_icon);
    register_class("Radar98Main", main_proc, CS_DBLCLKS, g_icon);

    fit_window(&win_x, &win_y, &g_win_w, &g_win_h);
    CreateWindowEx(WS_EX_APPWINDOW, "Radar98Main", APP_NAME,
                   WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN,
                   win_x, win_y, g_win_w, g_win_h, NULL, NULL, inst, NULL);
    if (!g_main) return 1;
    SendMessage(g_main, WM_SETICON, ICON_SMALL, (LPARAM)g_icon_small);
    ShowWindow(g_main, show);
    UpdateWindow(g_main);
    SetFocus(g_scope);

    g_wake = CreateEvent(NULL, FALSE, FALSE, NULL);
    CreateThread(NULL, 0, poll_thread, NULL, 0, &tid);
    while (GetMessage(&m, NULL, 0, 0)) {
        if (m.message == WM_WHEEL) {                 /* a roda age no painel sob o mouse */
            HWND under = WindowFromPoint(m.pt);
            if (under && IsChild(g_main, under)) m.hwnd = under;
        }
        if (translate_key(&m)) continue;
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    WSACleanup();
    return (int)m.wParam;
}
