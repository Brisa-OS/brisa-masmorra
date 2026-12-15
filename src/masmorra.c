/*
 * Brisa Masmorra 1.0 (15/12): RPG de masmorra por turnos (estilo Pixel Dungeon), nativo (C + cairo + estacao.h),
 * feito para o toque e para o A13 (docs/08, "RPG para toque").
 * - Toque numa casa: o herói anda até lá (caminho mais curto, um passo por turno; para se aparecer inimigo ou se apanhar).
 *   Toque num inimigo: anda até ele e ataca. Toque no próprio herói: pega o item / desce a escada / espera.
 *   Itens são pegos ao passar por cima. Toque na escada: anda até ela e desce.
 * - Barra lateral fixa: andar, vida, nível, fome; botões Mochila, Esperar (segurar = descansar) e Menu; ✕ salva e sai.
 * - 5 andares gerados (salas + corredores), névoa (visto/visível), 5 monstros + o chefe; vitória = Amuleto da Brisa no 5º.
 * - Leve: só redesenha em evento (select sem prazo quando parado); passos animados a cada 110 ms só enquanto anda.
 * - Salva sozinho ao sair (e a cada andar) em ~/.estacao/masmorra.salvo; recorde em ~/.estacao/masmorra.recorde.
 * Arte: Kenney "Tiny Dungeon" 1.0 (CC0, www.kenney.nl), /usr/share/masmorra/tiles.png; sem ela, desenho simples em cairo.
 * Prévia no PC: MASMORRA_PNG=saida.png MASMORRA_CENA=inicio|andando|combate|mochila|menu|ajuda|fim|vitoria
 * Teclado (opcional): setas/numérico andam, espaço espera, I mochila, Esc fecha a tela aberta ou salva e sai.
 */
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <time.h>
#include "estacao.h"

#ifndef TILES_ARQ
#define TILES_ARQ "/usr/share/masmorra/tiles.png"
#endif
#define CEL 48          /* casa na tela (tiles de 16 px × 3) */
#define MW 48           /* mapa: 48 × 36 casas */
#define MH 36
#define MOCH 12         /* espaços na mochila */
#define MAXM 40
#define MAXI 48
#define NMSG 6
#define ANDARES 5
#define BARRA 150       /* largura da barra lateral */
#define MSGH 58         /* faixa de mensagens (2 linhas) */
#define RAIO 8          /* alcance da visão */
#define VERSAO_SALVO 1
#define MAGIA 0x4d41534dU
#define PASSO_S 0.11    /* intervalo entre passos andando */
#define SEGURA_S 0.6    /* segurar "Esperar" = descansar */

enum { PAREDE, CHAO, ESCADA };
enum { I_NADA, I_CURA, I_VIGOR, I_PAO, I_ADAGA, I_ESPCURTA, I_ESPADA, I_MACHADO, I_MARTELO, I_ESC_MADEIRA, I_ESC_FERRO, I_AMULETO, NITENS };
enum { C_CONSUMO, C_ARMA, C_ESCUDO, C_AMULETO };
typedef struct { const char *nome; char gen; int tile, classe, a, b, andar; } DefItem;   /* a-b: dano (arma) ou defesa (a) */
static const DefItem ITEM[NITENS] = {
    {"nada", 'o', -1, C_CONSUMO, 0, 0, 99},
    {"poção de cura", 'a', 115, C_CONSUMO, 0, 0, 1},
    {"poção de vigor", 'a', 116, C_CONSUMO, 0, 0, 2},
    {"pão", 'o', 66, C_CONSUMO, 0, 0, 1},
    {"adaga", 'a', 103, C_ARMA, 1, 4, 1},
    {"espada curta", 'a', 104, C_ARMA, 2, 6, 1},
    {"espada", 'a', 106, C_ARMA, 3, 8, 2},
    {"machado", 'o', 119, C_ARMA, 4, 10, 3},
    {"martelo de guerra", 'o', 117, C_ARMA, 5, 13, 4},
    {"escudo de madeira", 'o', 101, C_ESCUDO, 1, 0, 1},
    {"escudo de ferro", 'o', 102, C_ESCUDO, 3, 0, 3},
    {"Amuleto da Brisa", 'o', -2, C_AMULETO, 0, 0, 99},
};
enum { M_RATO, M_MORCEGO, M_GOSMA, M_ARANHA, M_OGRO, M_DEMONIO, NMONS };
typedef struct { const char *nome; char gen; int tile, hp, dmin, dmax, def, acerto, xp; const char *verbo; } DefMon;
static const DefMon MON[NMONS] = {
    {"rato", 'o', 123, 5, 1, 3, 0, 60, 1, "mordeu"},
    {"morcego", 'o', 120, 6, 1, 4, 0, 65, 2, "mordeu"},       /* voa meio sem rumo */
    {"gosma", 'a', 108, 12, 2, 5, 1, 65, 4, "queimou"},       /* lenta: age um turno sim, outro não */
    {"aranha", 'a', 122, 13, 3, 6, 1, 75, 6, "picou"},
    {"ogro", 'o', 109, 22, 3, 8, 2, 65, 10, "esmagou"},
    {"demônio", 'o', 110, 45, 5, 10, 3, 80, 25, "golpeou"},   /* chefe, guarda o amuleto */
};
static const int SORTEIO[ANDARES][3] = {   /* monstros de cada andar */
    {M_RATO, M_RATO, M_MORCEGO}, {M_RATO, M_MORCEGO, M_GOSMA}, {M_MORCEGO, M_GOSMA, M_ARANHA},
    {M_GOSMA, M_ARANHA, M_OGRO}, {M_ARANHA, M_OGRO, M_OGRO}};
#define T_HEROI 97
#define T_TUMULO 65

typedef struct { int tipo, x, y, hp, acordado; } Monstro;
typedef struct { int tipo, x, y; } ItemChao;
typedef struct {   /* tudo o que vai para o arquivo salvo */
    uint32_t magia, versao, tamanho, rng;
    int andar, estado;   /* estado: 0 jogando, 1 morreu, 2 venceu */
    unsigned char mapa[MH][MW], visto[MH][MW];
    int hx, hy, hp, hpmax, nivel, xp, saciedade, arma, escudo;
    int mochila[MOCH], qtd[MOCH], nmoch;   /* consumíveis iguais empilham (qtd) */
    Monstro mon[MAXM]; int nmon;
    ItemChao it[MAXI]; int nit;
    int turno, mortes, acao;
    char causa[64];
    char msg[NMSG][100]; int msg_acao[NMSG], nmsg;
} Jogo;
static Jogo J;

/* ---------- estado da tela (não salvo) ---------- */
static Display *d; static Window win; static int W = 800, H = 480, scr;
static cairo_surface_t *sup, *folha16, *folha48; static cairo_t *cr;
static unsigned char vis[MH][MW];
static int MAPW = 800 - BARRA, cam_x, cam_y;
static int tela;                 /* 0 jogo, 1 mochila, 2 menu, 3 ajuda */
static int confirma_novo, sair;
static int andando, alvo_x, alvo_y, alvo_escada; static uint64_t vistos_antes; static int hp_antes;
static int toque_cx = -1, toque_cy = -1;   /* casa sob o dedo (realce) */
static struct { int x, y; char t[12]; const char *cor; } efe[16]; static int nefe;
static char arq_salvo[300], arq_rec[300];
static int rec_pontos, rec_andar, rec_vitorias, pontos_partida, recorde_novo;
static volatile sig_atomic_t termina;

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
static double agora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static uint32_t rnd(void) { uint32_t x = J.rng; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return J.rng = x ? x : 0x9e3779b9U; }
static int sorteia(int a, int b) { return b <= a ? a : a + (int)(rnd() % (uint32_t)(b - a + 1)); }

/* ---------- textos ---------- */
static const char *nome_m(int t, int maiusc) {   /* "o rato" / "A gosma" */
    static char b[4][48]; static int k; k = (k + 1) & 3;
    snprintf(b[k], sizeof b[k], "%s %s", MON[t].gen == 'a' ? (maiusc ? "A" : "a") : (maiusc ? "O" : "o"), MON[t].nome); return b[k];
}
static const char *um_m(int t) { static char b[48]; snprintf(b, sizeof b, "%s %s", MON[t].gen == 'a' ? "uma" : "um", MON[t].nome); return b; }
static const char *nome_i(int t) {   /* "a adaga" / "o pão" */
    static char b[2][48]; static int k; k ^= 1;
    snprintf(b[k], sizeof b[k], "%s %s", ITEM[t].gen == 'a' ? "a" : "o", ITEM[t].nome); return b[k];
}
static void msg(const char *fmt, ...) {
    if (J.nmsg == NMSG) { memmove(J.msg[0], J.msg[1], sizeof J.msg[0] * (NMSG - 1)); memmove(J.msg_acao, J.msg_acao + 1, sizeof J.msg_acao[0] * (NMSG - 1)); J.nmsg--; }
    va_list ap; va_start(ap, fmt); vsnprintf(J.msg[J.nmsg], sizeof J.msg[0], fmt, ap); va_end(ap);
    J.msg_acao[J.nmsg++] = J.acao;
}
static void efeito(int x, int y, const char *cor, const char *fmt, ...) {
    if (nefe >= 16) return;
    efe[nefe].x = x; efe[nefe].y = y; efe[nefe].cor = cor;
    va_list ap; va_start(ap, fmt); vsnprintf(efe[nefe].t, sizeof efe[nefe].t, fmt, ap); va_end(ap); nefe++;
}
static void inicio_acao(void) { J.acao++; nefe = 0; }

/* ---------- arquivos ---------- */
static void caminhos(void) {
    const char *h = getenv("HOME"); if (!h || !*h) h = "/root";
    snprintf(arq_salvo, sizeof arq_salvo, "%s/.estacao/masmorra.salvo", h);
    snprintf(arq_rec, sizeof arq_rec, "%s/.estacao/masmorra.recorde", h);
}
static void cria_pasta(const char *arq) {
    char p[300]; snprintf(p, sizeof p, "%s", arq); char *b = strrchr(p, '/'); if (b) { *b = 0; mkdir(p, 0755); }
}
static void le_recorde(void) {
    FILE *f = fopen(arq_rec, "r"); if (!f) return;
    if (fscanf(f, "%d %d %d", &rec_pontos, &rec_andar, &rec_vitorias) < 1) rec_pontos = 0;
    fclose(f);
}
static void grava_recorde(void) {
    cria_pasta(arq_rec); FILE *f = fopen(arq_rec, "w"); if (!f) return;
    fprintf(f, "%d %d %d\n", rec_pontos, rec_andar, rec_vitorias); fclose(f);
}
static void salva(void) {
    if (!arq_salvo[0]) return;
    if (J.estado) { unlink(arq_salvo); return; }   /* partida acabada: na próxima, jogo novo */
    char tmp[310]; snprintf(tmp, sizeof tmp, "%s.novo", arq_salvo); cria_pasta(arq_salvo);
    FILE *f = fopen(tmp, "wb"); if (!f) return;
    int ok = fwrite(&J, sizeof J, 1, f) == 1; ok = (fclose(f) == 0) && ok;
    if (ok) rename(tmp, arq_salvo); else unlink(tmp);
}
static int carrega(void) {
    FILE *f = fopen(arq_salvo, "rb"); if (!f) return 0;
    static Jogo t; size_t n = fread(&t, 1, sizeof t, f); fclose(f);
    if (n != sizeof t || t.magia != MAGIA || t.versao != VERSAO_SALVO || t.tamanho != sizeof t || t.estado) return 0;
    if (t.andar < 1 || t.andar > ANDARES || t.hx < 0 || t.hy < 0 || t.hx >= MW || t.hy >= MH || t.hp <= 0 || t.hpmax <= 0) return 0;
    if (t.nmon < 0 || t.nmon > MAXM || t.nit < 0 || t.nit > MAXI || t.nmoch < 0 || t.nmoch > MOCH || t.nmsg < 0 || t.nmsg > NMSG) return 0;
    if (t.arma < 0 || t.arma >= NITENS || t.escudo < 0 || t.escudo >= NITENS) return 0;
    for (int i = 0; i < t.nmon; i++) if (t.mon[i].tipo < 0 || t.mon[i].tipo >= NMONS || t.mon[i].x < 0 || t.mon[i].x >= MW || t.mon[i].y < 0 || t.mon[i].y >= MH) return 0;
    for (int i = 0; i < t.nit; i++) if (t.it[i].tipo <= 0 || t.it[i].tipo >= NITENS || t.it[i].x < 0 || t.it[i].x >= MW || t.it[i].y < 0 || t.it[i].y >= MH) return 0;
    for (int i = 0; i < t.nmoch; i++) if (t.mochila[i] <= 0 || t.mochila[i] >= NITENS || t.qtd[i] < 1 || t.qtd[i] > 99) return 0;
    for (int i = 0; i < NMSG; i++) t.msg[i][sizeof t.msg[i] - 1] = 0;
    t.causa[sizeof t.causa - 1] = 0;
    J = t; return 1;
}

/* ---------- mapa ---------- */
static int passavel(int x, int y) { return x >= 0 && y >= 0 && x < MW && y < MH && J.mapa[y][x] != PAREDE; }
static int pode_passo(int x, int y, int dx, int dy) {   /* diagonal só sem cortar quina de parede */
    if (!passavel(x + dx, y + dy)) return 0;
    return !(dx && dy) || (passavel(x + dx, y) && passavel(x, y + dy));
}
static int monstro_em(int x, int y) { for (int i = 0; i < J.nmon; i++) if (J.mon[i].x == x && J.mon[i].y == y) return i; return -1; }
static int item_em(int x, int y) { for (int i = 0; i < J.nit; i++) if (J.it[i].x == x && J.it[i].y == y) return i; return -1; }
static const int DX8[8] = {0, 1, 0, -1, 1, 1, -1, -1}, DY8[8] = {-1, 0, 1, 0, -1, 1, 1, -1};
static short fila_[MW * MH]; static short dist[MH][MW], pai[MH][MW];

/* BFS (custo 1 também na diagonal, como no Pixel Dungeon: aqui equivale ao A*) a partir de (x0,y0);
   so_visto: só por casas já vistas; bloqueia: casas com monstro visível bloqueiam (menos o alvo) */
static void bfs(int x0, int y0, int so_visto, int bloqueia, int ax, int ay) {
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) dist[y][x] = -1;
    int ini = 0, fim = 0; dist[y0][x0] = 0; pai[y0][x0] = -1; fila_[fim++] = y0 * MW + x0;
    while (ini < fim) {
        int c = fila_[ini++], cx = c % MW, cy = c / MW;
        if (bloqueia && cx == ax && cy == ay) continue;
        for (int k = 0; k < 8; k++) {
            int nx = cx + DX8[k], ny = cy + DY8[k];
            if (!pode_passo(cx, cy, DX8[k], DY8[k]) || dist[ny][nx] >= 0) continue;
            if (so_visto && !J.visto[ny][nx]) continue;
            if (bloqueia && !(nx == ax && ny == ay)) { int m = monstro_em(nx, ny); if (m >= 0 && vis[ny][nx]) continue; }
            dist[ny][nx] = dist[cy][cx] + 1; pai[ny][nx] = (short)c; fila_[fim++] = ny * MW + nx;
        }
    }
}
/* próximo passo do herói até (ax,ay); 0 se não há caminho */
static int proximo_passo(int ax, int ay, int *px, int *py) {
    bfs(J.hx, J.hy, 1, 1, ax, ay);
    if (dist[ay][ax] < 0) bfs(J.hx, J.hy, 0, 1, ax, ay);   /* sem rota pelo já visto (ex.: visto por uma quina): tenta pelo resto */
    if (dist[ay][ax] < 0) return 0;
    int c = ay * MW + ax;
    while (pai[c / MW][c % MW] != J.hy * MW + J.hx) { c = pai[c / MW][c % MW]; if (c < 0) return 0; }
    *px = c % MW; *py = c / MW; return 1;
}
static int linha_livre(int x0, int y0, int x1, int y1) {   /* Bresenham: casas do meio sem parede */
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
        if (x0 == x1 && y0 == y1) return 1;
        int e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; }
        if ((x0 != x1 || y0 != y1) && J.mapa[y0][x0] == PAREDE) return 0;
    }
}
static void fov(void) {
    memset(vis, 0, sizeof vis);
    for (int dy = -RAIO; dy <= RAIO; dy++) for (int dx = -RAIO; dx <= RAIO; dx++) {
        int x = J.hx + dx, y = J.hy + dy;
        if (x < 0 || y < 0 || x >= MW || y >= MH || dx * dx + dy * dy > RAIO * RAIO + RAIO) continue;
        if (linha_livre(J.hx, J.hy, x, y)) vis[y][x] = 1;
    }
    /* paredes encostadas num chão visível também aparecem (quinas das salas) */
    for (int y = MAX(0, J.hy - RAIO - 1); y <= MIN(MH - 1, J.hy + RAIO + 1); y++)
        for (int x = MAX(0, J.hx - RAIO - 1); x <= MIN(MW - 1, J.hx + RAIO + 1); x++) {
            if (J.mapa[y][x] != PAREDE || vis[y][x]) continue;
            for (int k = 0; k < 8; k++) { int nx = x + DX8[k], ny = y + DY8[k];
                if (nx >= 0 && ny >= 0 && nx < MW && ny < MH && J.mapa[ny][nx] != PAREDE && vis[ny][nx] == 1) { vis[y][x] = 2; break; } }
        }
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) if (vis[y][x]) J.visto[y][x] = 1;
}
static uint64_t monstros_visiveis(void) {
    uint64_t b = 0; for (int i = 0; i < J.nmon; i++) if (vis[J.mon[i].y][J.mon[i].x]) b |= 1ULL << i; return b;
}

/* ---------- geração do andar ---------- */
typedef struct { int x, y, w, h; } Sala;
static void cava(int x, int y) { if (x > 0 && y > 0 && x < MW - 1 && y < MH - 1 && J.mapa[y][x] == PAREDE) J.mapa[y][x] = CHAO; }
static void corredor(int x1, int y1, int x2, int y2) {
    int horiz_primeiro = sorteia(0, 1);
    int x = x1, y = y1;
    if (horiz_primeiro) { while (x != x2) { cava(x, y); x += x2 > x ? 1 : -1; } while (y != y2) { cava(x, y); y += y2 > y ? 1 : -1; } }
    else { while (y != y2) { cava(x, y); y += y2 > y ? 1 : -1; } while (x != x2) { cava(x, y); x += x2 > x ? 1 : -1; } }
    cava(x2, y2);
}
static int casa_livre(int x, int y) { return J.mapa[y][x] == CHAO && monstro_em(x, y) < 0 && item_em(x, y) < 0 && !(x == J.hx && y == J.hy); }
static int casa_na_sala(const Sala *s, int *x, int *y) {
    for (int t = 0; t < 30; t++) { *x = sorteia(s->x, s->x + s->w - 1); *y = sorteia(s->y, s->y + s->h - 1); if (casa_livre(*x, *y)) return 1; }
    return 0;
}
static void poe_monstro(int tipo, int x, int y) {
    if (J.nmon >= MAXM) return;
    J.mon[J.nmon++] = (Monstro){tipo, x, y, MON[tipo].hp + (J.andar - 1) * MON[tipo].hp / 8, 0};
}
static void poe_item(int tipo, int x, int y) { if (J.nit < MAXI) J.it[J.nit++] = (ItemChao){tipo, x, y}; }
static int sorteia_item(void) {
    int r = sorteia(1, 100);
    if (r <= 32) return I_CURA;
    if (r <= 42) return J.andar >= 2 ? I_VIGOR : I_CURA;
    if (r <= 60) return I_PAO;
    int cand[8], n = 0;
    for (int t = I_ESPCURTA; t <= I_ESC_FERRO; t++) if (ITEM[t].andar <= J.andar) cand[n++] = t;
    return cand[sorteia(0, n - 1)];
}
static void gera_andar(void) {
    memset(J.mapa, PAREDE, sizeof J.mapa); memset(J.visto, 0, sizeof J.visto); J.nmon = 0; J.nit = 0;
    Sala s[12]; int ns = 0;
    for (int t = 0; ns < 10 && (t < 400 || ns < 4); t++) {   /* pelo menos 4 salas */
        int w = sorteia(4, 9), h = sorteia(3, 6), x = sorteia(2, MW - w - 2), y = sorteia(2, MH - h - 2), ok = 1;
        for (int k = 0; k < ns && ok; k++)
            if (x <= s[k].x + s[k].w + 1 && x + w + 1 >= s[k].x && y <= s[k].y + s[k].h + 1 && y + h + 1 >= s[k].y) ok = 0;
        if (ok) s[ns++] = (Sala){x, y, w, h};
    }
    for (int i = 1; i < ns; i++) for (int j = i; j > 0 && s[j].x < s[j - 1].x; j--) { Sala t = s[j]; s[j] = s[j - 1]; s[j - 1] = t; }   /* da esquerda para a direita */
    for (int k = 0; k < ns; k++) for (int y = s[k].y; y < s[k].y + s[k].h; y++) for (int x = s[k].x; x < s[k].x + s[k].w; x++) J.mapa[y][x] = CHAO;
    for (int k = 1; k < ns; k++) corredor(s[k - 1].x + s[k - 1].w / 2, s[k - 1].y + s[k - 1].h / 2, s[k].x + s[k].w / 2, s[k].y + s[k].h / 2);
    if (ns > 3) { int a = sorteia(0, ns - 3), b = a + 2; corredor(s[a].x + s[a].w / 2, s[a].y + s[a].h / 2, s[b].x + s[b].w / 2, s[b].y + s[b].h / 2); }   /* um atalho */
    int ini = sorteia(0, 1) ? 0 : ns - 1;   /* começa numa ponta */
    J.hx = s[ini].x + s[ini].w / 2; J.hy = s[ini].y + s[ini].h / 2;
    bfs(J.hx, J.hy, 0, 0, -1, -1);
    int longe = ini, dl = -1;
    for (int k = 0; k < ns; k++) { int dd = dist[s[k].y + s[k].h / 2][s[k].x + s[k].w / 2]; if (k != ini && dd > dl) { dl = dd; longe = k; } }
    int ex = s[longe].x + s[longe].w / 2, ey = s[longe].y + s[longe].h / 2;
    if (J.andar < ANDARES) J.mapa[ey][ex] = ESCADA;
    else {   /* último andar: o amuleto, guardado pelo demônio */
        poe_item(I_AMULETO, ex, ey);
        int mx = ex, my = ey; for (int k = 0; k < 8; k++) if (casa_livre(ex + DX8[k], ey + DY8[k])) { mx = ex + DX8[k]; my = ey + DY8[k]; break; }
        poe_monstro(M_DEMONIO, mx, my);
    }
    int nm = 3 + J.andar * 3 / 2;
    for (int i = 0; i < nm; i++) {
        int k = sorteia(0, ns - 1), x, y; if (k == ini) k = (k + 1) % ns;
        if (casa_na_sala(&s[k], &x, &y)) poe_monstro(SORTEIO[J.andar - 1][sorteia(0, 2)], x, y);
    }
    int ni = 3 + sorteia(0, 2);
    for (int i = 0; i < ni; i++) {
        int k = sorteia(0, ns - 1), x, y;
        if (casa_na_sala(&s[k], &x, &y)) poe_item(i == 0 ? I_PAO : sorteia_item(), x, y);
    }
}
static void novo_jogo(uint32_t semente) {
    memset(&J, 0, sizeof J);
    J.magia = MAGIA; J.versao = VERSAO_SALVO; J.tamanho = sizeof J; J.rng = semente ? semente : 1;
    J.andar = 1; J.hp = J.hpmax = 20; J.nivel = 1; J.saciedade = 900; J.arma = I_ADAGA;
    J.mochila[0] = I_CURA; J.mochila[1] = I_PAO; J.qtd[0] = J.qtd[1] = 1; J.nmoch = 2;
    gera_andar(); fov();
    tela = 0; andando = 0; nefe = 0; confirma_novo = 0;
    msg("Toque no chão para andar."); msg("Ache a escada e desça até o 5º andar!");
}

/* ---------- regras ---------- */
static void fim_de_jogo(int venceu, const char *causa) {
    J.estado = venceu ? 2 : 1; andando = 0; tela = 0;
    snprintf(J.causa, sizeof J.causa, "%s", causa);
    pontos_partida = J.andar * 100 + J.mortes * 10 + J.nivel * 20 + (venceu ? 1000 : 0);
    recorde_novo = pontos_partida > rec_pontos;
    if (recorde_novo) rec_pontos = pontos_partida;
    if (J.andar > rec_andar) rec_andar = J.andar;
    if (venceu) rec_vitorias++;
    grava_recorde(); salva();   /* salva() apaga o jogo salvo */
}
static void sobe_nivel(void) {
    while (J.xp >= J.nivel * 8) {
        J.xp -= J.nivel * 8; J.nivel++; J.hpmax += 5; J.hp = MIN(J.hpmax, J.hp + 5);
        msg("Você subiu para o nível %d!", J.nivel); efeito(J.hx, J.hy, "#ffd54a", "Nível %d", J.nivel);
    }
}
static void heroi_ataca(int m) {
    Monstro *mo = &J.mon[m]; const DefMon *dm = &MON[mo->tipo];
    mo->acordado = 12;
    int ac = 75 + 3 * J.nivel - 8 * dm->def; ac = MAX(30, MIN(95, ac));
    if (sorteia(1, 100) > ac) { msg("Você errou %s", nome_m(mo->tipo, 0)); efeito(mo->x, mo->y, "#cfd8dc", "errou"); return; }
    int dano = sorteia(ITEM[J.arma].a, ITEM[J.arma].b) + (J.nivel - 1) / 2 - dm->def; if (dano < 1) dano = 1;
    mo->hp -= dano; efeito(mo->x, mo->y, "#ffeb3b", "-%d", dano);
    if (mo->hp > 0) { msg("Você acertou %s (%d)", nome_m(mo->tipo, 0), dano); return; }
    msg("Você derrotou %s!", nome_m(mo->tipo, 0));
    J.mortes++; J.xp += dm->xp;
    J.mon[m] = J.mon[--J.nmon];
    sobe_nivel();
}
static void monstro_ataca(Monstro *mo) {
    const DefMon *dm = &MON[mo->tipo]; int def = J.escudo ? ITEM[J.escudo].a : 0;
    int ac = dm->acerto - 6 * def; ac = MAX(20, MIN(95, ac));
    if (sorteia(1, 100) > ac) { msg("%s errou você", nome_m(mo->tipo, 1)); return; }
    int dano = sorteia(dm->dmin, dm->dmax) + (J.andar - 1) / 2 - def; if (dano < 1) dano = 1;
    J.hp -= dano; efeito(J.hx, J.hy, "#ff5252", "-%d", dano);
    msg("%s %s você (%d)", nome_m(mo->tipo, 1), dm->verbo, dano);
    if (J.hp <= 0) { char c[64]; snprintf(c, sizeof c, "Derrotado por %s", um_m(mo->tipo)); J.hp = 0; fim_de_jogo(0, c); }
}
static void monstros_agem(void) {
    bfs(J.hx, J.hy, 0, 0, -1, -1);   /* mapa de distâncias até o herói (um BFS por turno para todos) */
    for (int i = 0; i < J.nmon && !J.estado; i++) {
        Monstro *mo = &J.mon[i];
        if (vis[mo->y][mo->x] && abs(mo->x - J.hx) <= 7 && abs(mo->y - J.hy) <= 7) mo->acordado = 12;
        if (!mo->acordado) continue;
        if (mo->tipo == M_GOSMA && (J.turno & 1)) continue;
        int dx = J.hx - mo->x, dy = J.hy - mo->y;
        if (abs(dx) <= 1 && abs(dy) <= 1 && pode_passo(mo->x, mo->y, dx, dy)) { monstro_ataca(mo); continue; }
        if (!vis[mo->y][mo->x]) mo->acordado--;   /* perdeu o herói de vista: desiste depois de um tempo */
        int melhor = -1, md = dist[mo->y][mo->x] < 0 ? 9999 : dist[mo->y][mo->x], k0 = sorteia(0, 7);
        int erratico = mo->tipo == M_MORCEGO && sorteia(1, 100) <= 40;
        for (int j = 0; j < 8; j++) {
            int k = (k0 + j) & 7, nx = mo->x + DX8[k], ny = mo->y + DY8[k];
            if (!pode_passo(mo->x, mo->y, DX8[k], DY8[k]) || monstro_em(nx, ny) >= 0 || (nx == J.hx && ny == J.hy)) continue;
            if (erratico) { melhor = k; break; }
            if (dist[ny][nx] >= 0 && dist[ny][nx] < md) { md = dist[ny][nx]; melhor = k; }
        }
        if (melhor >= 0) { mo->x += DX8[melhor]; mo->y += DY8[melhor]; }
    }
}
static void aparece_monstro(void) {   /* de vez em quando surge um monstro longe da vista (descansar não é de graça) */
    if (J.nmon >= MAXM) return;
    for (int t = 0; t < 60; t++) {
        int x = sorteia(1, MW - 2), y = sorteia(1, MH - 2);
        if (casa_livre(x, y) && !vis[y][x] && (abs(x - J.hx) > RAIO || abs(y - J.hy) > RAIO)) { poe_monstro(SORTEIO[J.andar - 1][sorteia(0, 2)], x, y); return; }
    }
}
static void fim_de_turno(void) {
    J.turno++;
    if (J.saciedade > 0) {
        J.saciedade--;
        if (J.saciedade == 150) msg("Você está com fome.");
        if (J.saciedade == 0) msg("Você está faminto! Coma algo.");
        if (J.hp < J.hpmax && J.turno % (J.nivel >= 4 ? 5 : 7) == 0) J.hp++;
    } else if (J.turno % 10 == 0) {
        J.hp--; efeito(J.hx, J.hy, "#ff9800", "fome");
        if (J.hp <= 0) { J.hp = 0; fim_de_jogo(0, "Morreu de fome"); return; }
    }
    fov();
    monstros_agem();
    if (J.turno % 90 == 0) aparece_monstro();
}
static int pega(void) {   /* pega o item sob o herói; 1 se pegou */
    int i = item_em(J.hx, J.hy); if (i < 0) return 0;
    int t = J.it[i].tipo;
    if (t == I_AMULETO) { J.it[i] = J.it[--J.nit]; msg("Você pegou o Amuleto da Brisa!"); fim_de_jogo(1, "Saiu com o Amuleto da Brisa"); return 1; }
    int s = -1;
    if (ITEM[t].classe == C_CONSUMO) for (int k = 0; k < J.nmoch; k++) if (J.mochila[k] == t && J.qtd[k] < 99) s = k;
    if (s >= 0) J.qtd[s]++;
    else if (J.nmoch >= MOCH) { msg("Mochila cheia: use algo antes"); return 0; }
    else { J.mochila[J.nmoch] = t; J.qtd[J.nmoch++] = 1; }
    J.it[i] = J.it[--J.nit];
    msg("Você pegou %s", nome_i(t)); return 1;
}
static void desce(void) {
    if (J.mapa[J.hy][J.hx] != ESCADA) return;
    J.andar++; andando = 0;
    gera_andar(); fov();
    if (J.andar > rec_andar) { rec_andar = J.andar; grava_recorde(); }
    if (J.andar == ANDARES) msg("Último andar! O Amuleto da Brisa está aqui.");
    else msg("Você desceu ao andar %d", J.andar);
    salva();
}
static void espera(int n_turnos) {   /* 1 = esperar; mais = descansar (para ao curar, ao ver inimigo ou com fome) */
    if (J.estado) return;
    inicio_acao();
    if (n_turnos > 1) {
        if (monstros_visiveis()) { msg("Não dá para descansar com inimigos por perto"); n_turnos = 1; }
        else if (J.hp >= J.hpmax) { msg("Sua vida já está cheia"); return; }
        else msg("Você descansa...");
    }
    int hp0 = J.hp;
    for (int i = 0; i < n_turnos && !J.estado; i++) {
        fim_de_turno();
        if (n_turnos == 1) break;
        if (J.hp >= J.hpmax) { msg("Você descansou: vida cheia"); break; }
        if (monstros_visiveis()) { int m = __builtin_ctzll(monstros_visiveis()); msg("Você vê %s!", um_m(J.mon[m].tipo)); break; }
        if (J.hp < hp0 || J.saciedade == 0) break;
    }
}
/* um passo da caminhada (chamado na hora do toque e depois a cada PASSO_S) */
static void passo_auto(void) {
    if (!andando || J.estado) { andando = 0; return; }
    if (J.hx == alvo_x && J.hy == alvo_y) { andando = 0; return; }
    int nx, ny;
    if (!proximo_passo(alvo_x, alvo_y, &nx, &ny)) { andando = 0; msg("Não há caminho até lá"); return; }
    inicio_acao();
    int m = monstro_em(nx, ny);
    if (m >= 0) { andando = 0; heroi_ataca(m); fim_de_turno(); return; }
    J.hx = nx; J.hy = ny;
    pega();
    fim_de_turno();
    if (J.estado) { andando = 0; return; }
    uint64_t v = monstros_visiveis();
    if (v & ~vistos_antes) { int k = __builtin_ctzll(v & ~vistos_antes); msg("Você vê %s!", um_m(J.mon[k].tipo)); andando = 0; }
    vistos_antes = v;
    if (J.hp < hp_antes) andando = 0;   /* apanhou: para e deixa o jogador decidir */
    hp_antes = J.hp;
    if (J.hx == alvo_x && J.hy == alvo_y) { andando = 0; if (alvo_escada) desce(); }
}
static void tocou_casa(int cx, int cy) {
    if (J.estado || cx < 0 || cy < 0 || cx >= MW || cy >= MH) return;
    if (cx == J.hx && cy == J.hy) {   /* no próprio herói */
        inicio_acao();
        if (item_em(cx, cy) >= 0) { if (pega()) return; }
        if (J.mapa[cy][cx] == ESCADA) { desce(); return; }
        espera(1); return;
    }
    if (!J.visto[cy][cx]) { inicio_acao(); msg("Ainda não explorado"); return; }
    if (J.mapa[cy][cx] == PAREDE) return;
    int m = monstro_em(cx, cy);
    if (m >= 0 && vis[cy][cx] && abs(cx - J.hx) <= 1 && abs(cy - J.hy) <= 1 && pode_passo(J.hx, J.hy, cx - J.hx, cy - J.hy)) {
        inicio_acao(); heroi_ataca(m); fim_de_turno(); return;
    }
    andando = 1; alvo_x = cx; alvo_y = cy; alvo_escada = J.mapa[cy][cx] == ESCADA;
    vistos_antes = monstros_visiveis(); hp_antes = J.hp;
    passo_auto();
}
static void tira_da_mochila(int s) {
    if (--J.qtd[s] > 0) return;
    for (int i = s; i < J.nmoch - 1; i++) { J.mochila[i] = J.mochila[i + 1]; J.qtd[i] = J.qtd[i + 1]; }
    J.nmoch--;
}
static void usa(int s) {
    if (s < 0 || s >= J.nmoch || J.estado) return;
    inicio_acao();
    int t = J.mochila[s];
    switch (ITEM[t].classe) {
    case C_CONSUMO:
        if (t == I_CURA) {
            if (J.hp >= J.hpmax) { msg("Sua vida já está cheia"); return; }
            int c = MAX(8, J.hpmax / 2); c = MIN(c, J.hpmax - J.hp); J.hp += c;
            msg("Você bebeu a poção: +%d de vida", c); efeito(J.hx, J.hy, "#69f0ae", "+%d", c);
        } else if (t == I_VIGOR) {
            J.hpmax += 4; J.hp = J.hpmax; msg("Você se sente mais forte! Vida máxima %d", J.hpmax); efeito(J.hx, J.hy, "#69f0ae", "+4");
        } else if (t == I_PAO) {
            if (J.saciedade > 850) { msg("Você está sem fome agora"); return; }
            J.saciedade = MIN(1000, J.saciedade + 600); msg("Você comeu o pão. Que delícia!");
        }
        tira_da_mochila(s); break;
    case C_ARMA: { int velho = J.arma; J.arma = t; if (velho) J.mochila[s] = velho; else tira_da_mochila(s);
        msg("Você empunhou %s (dano %d-%d)", nome_i(t), ITEM[t].a, ITEM[t].b); break; }
    case C_ESCUDO: { int velho = J.escudo; J.escudo = t; if (velho) J.mochila[s] = velho; else tira_da_mochila(s);
        msg("Você equipou %s (defesa %d)", nome_i(t), ITEM[t].a); break; }
    default: return;
    }
    tela = 0;
    fim_de_turno();
}

/* ---------- desenho ---------- */
static void carrega_folha(cairo_surface_t *alvo) {
    const char *arq = getenv("MASMORRA_TILES"); if (!arq) arq = TILES_ARQ;
    folha16 = cairo_image_surface_create_from_png(arq);
    if (cairo_surface_status(folha16) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(folha16); folha16 = NULL; return; }
    int w = cairo_image_surface_get_width(folha16), h = cairo_image_surface_get_height(folha16);
    /* ampliada 3× uma vez só (no X fica no servidor: cada casa é uma cópia simples, sem escala) */
    folha48 = cairo_surface_create_similar(alvo, CAIRO_CONTENT_COLOR_ALPHA, w * 3, h * 3);
    cairo_t *c = cairo_create(folha48); cairo_scale(c, 3, 3); cairo_set_source_surface(c, folha16, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(c), CAIRO_FILTER_NEAREST); cairo_paint(c); cairo_destroy(c);
}
static void tile_simples(int id, double x, double y, double tam) {   /* sem a arte: forma simples colorida */
    static const char *cores[] = {"#8d6e63", "#78909c", "#66bb6a", "#ef5350", "#42a5f5", "#ab47bc", "#ffa726", "#26a69a"};
    if (id == 48 || id == 49) { est_cor(cr, "#5d4a36", 1); cairo_rectangle(cr, x, y, tam, tam); cairo_fill(cr); return; }
    if (id == 40) { est_cor(cr, "#4b5563", 1); cairo_rectangle(cr, x, y, tam, tam); cairo_fill(cr);
        est_cor(cr, "#374151", 1); cairo_rectangle(cr, x, y + tam * 0.45, tam, tam * 0.1); cairo_fill(cr); return; }
    est_cor(cr, cores[id % 8], 1); cairo_arc(cr, x + tam / 2, y + tam / 2, tam * 0.36, 0, 2 * M_PI); cairo_fill(cr);
}
static void tile(int id, int x, int y) {   /* casa de 48 px */
    if (!folha48) { tile_simples(id, x, y, CEL); return; }
    cairo_set_source_surface(cr, folha48, x - (id % 12) * CEL, y - (id / 12) * CEL);
    cairo_rectangle(cr, x, y, CEL, CEL); cairo_fill(cr);
}
static void tile_tam(int id, double x, double y, double tam) {   /* qualquer tamanho, sem borrar (pixel art) */
    if (!folha16) { tile_simples(id, x, y, tam); return; }
    cairo_save(cr); cairo_translate(cr, x, y); cairo_scale(cr, tam / 16, tam / 16);
    cairo_set_source_surface(cr, folha16, -(id % 12) * 16, -(id / 12) * 16);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
    cairo_rectangle(cr, 0, 0, 16, 16); cairo_fill(cr); cairo_restore(cr);
}
static void desenha_escada(double x, double y, double s) {
    est_cor(cr, "#1b1410", 1); est_ret(cr, x + s * 0.12, y + s * 0.12, s * 0.76, s * 0.76, s * 0.08); cairo_fill(cr);
    for (int k = 0; k < 4; k++) {
        double w = s * (0.64 - k * 0.12), h = s * 0.1;
        est_cor(cr, k % 2 ? "#a1887f" : "#bcaaa4", 1); cairo_rectangle(cr, x + (s - w) / 2, y + s * (0.2 + k * 0.16), w, h); cairo_fill(cr);
    }
}
static void desenha_amuleto(double x, double y, double s) {
    double cx = x + s / 2, cy = y + s * 0.6;
    est_cor(cr, "#ffd54a", 1); cairo_set_line_width(cr, s * 0.06);
    cairo_arc(cr, cx, y + s * 0.32, s * 0.24, M_PI * 1.05, M_PI * 1.95); cairo_stroke(cr);
    cairo_arc(cr, cx, cy, s * 0.22, 0, 2 * M_PI); cairo_fill(cr);
    est_cor(cr, "#29b6f6", 1); cairo_arc(cr, cx, cy, s * 0.13, 0, 2 * M_PI); cairo_fill(cr);
    est_cor(cr, "#ffffff", 0.7); cairo_arc(cr, cx - s * 0.05, cy - s * 0.05, s * 0.04, 0, 2 * M_PI); cairo_fill(cr);
}
static void desenha_item(int t, double x, double y, double s) {
    if (t == I_AMULETO) desenha_amuleto(x, y, s);
    else if (s == CEL) tile(ITEM[t].tile, (int)x, (int)y);
    else tile_tam(ITEM[t].tile, x, y, s);
}
static void camera(void) {
    int vh = H - MSGH / 2;
    cam_x = J.hx * CEL + CEL / 2 - MAPW / 2; cam_y = J.hy * CEL + CEL / 2 - vh / 2;
    cam_x = MAX(0, MIN(cam_x, MW * CEL - MAPW)); cam_y = MAX(0, MIN(cam_y, MH * CEL - vh));
}
static void desenha_mapa(void) {
    cairo_save(cr); cairo_rectangle(cr, 0, 0, MAPW, H); cairo_clip(cr);
    est_cor(cr, "#07090c", 1); cairo_paint(cr);
    camera();
    int x0 = cam_x / CEL, y0 = cam_y / CEL, x1 = MIN(MW - 1, (cam_x + MAPW) / CEL), y1 = MIN(MH - 1, (cam_y + H) / CEL);
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        if (!J.visto[y][x]) continue;
        int px = x * CEL - cam_x, py = y * CEL - cam_y;
        if (J.mapa[y][x] == PAREDE) tile(40, px, py);
        else { tile(((x * 7 + y * 13) % 9) ? 48 : 49, px, py); if (J.mapa[y][x] == ESCADA) desenha_escada(px, py, CEL); }
    }
    for (int i = 0; i < J.nit; i++) {   /* itens: lembrados nas casas já vistas */
        ItemChao *it = &J.it[i]; if (!J.visto[it->y][it->x]) continue;
        desenha_item(it->tipo, it->x * CEL - cam_x, it->y * CEL - cam_y, CEL);
    }
    for (int i = 0; i < J.nmon; i++) {   /* monstros: só os visíveis agora */
        Monstro *m = &J.mon[i]; if (!vis[m->y][m->x]) continue;
        int px = m->x * CEL - cam_x, py = m->y * CEL - cam_y;
        tile(MON[m->tipo].tile, px, py);
        int hpmax = MON[m->tipo].hp + (J.andar - 1) * MON[m->tipo].hp / 8;
        if (m->hp < hpmax) {
            est_cor(cr, "#000000", 0.6); cairo_rectangle(cr, px + 6, py + 1, CEL - 12, 6); cairo_fill(cr);
            est_cor(cr, "#ef5350", 1); cairo_rectangle(cr, px + 7, py + 2, (CEL - 14) * MAX(0, m->hp) / (double)hpmax, 4); cairo_fill(cr);
        }
    }
    tile(T_HEROI, J.hx * CEL - cam_x, J.hy * CEL - cam_y);
    /* névoa: o que foi visto mas não está à vista fica escurecido (um preenchimento só) */
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++)
        if (J.visto[y][x] && !vis[y][x]) cairo_rectangle(cr, x * CEL - cam_x, y * CEL - cam_y, CEL, CEL);
    est_cor(cr, "#07090c", 0.55); cairo_fill(cr);
    if (andando) {   /* destino da caminhada */
        est_cor(cr, "#ffd54a", 0.9); cairo_set_line_width(cr, 3);
        est_ret(cr, alvo_x * CEL - cam_x + 3, alvo_y * CEL - cam_y + 3, CEL - 6, CEL - 6, 8); cairo_stroke(cr);
    }
    if (toque_cx >= 0) {
        est_cor(cr, "#ffffff", 0.85); cairo_set_line_width(cr, 3);
        est_ret(cr, toque_cx * CEL - cam_x + 2, toque_cy * CEL - cam_y + 2, CEL - 4, CEL - 4, 8); cairo_stroke(cr);
    }
    for (int i = 0; i < nefe; i++) {   /* números do turno (dano, cura) */
        double ex = efe[i].x * CEL - cam_x + CEL / 2.0, ey = efe[i].y * CEL - cam_y + 18;
        cairo_select_font_face(cr, "DejaVu Sans", 0, CAIRO_FONT_WEIGHT_BOLD); cairo_set_font_size(cr, 17 * EST_FONTE);
        cairo_text_extents_t te; cairo_text_extents(cr, efe[i].t, &te);
        cairo_move_to(cr, ex - te.x_advance / 2, ey); cairo_text_path(cr, efe[i].t);
        est_cor(cr, "#000000", 0.85); cairo_set_line_width(cr, 3.5); cairo_stroke_preserve(cr);
        est_cor(cr, efe[i].cor, 1); cairo_fill(cr);
    }
    /* mensagens: as 2 últimas; as desta ação em branco */
    est_cor(cr, "#000000", 0.62); cairo_rectangle(cr, 0, H - MSGH, MAPW, MSGH); cairo_fill(cr);
    int n = MIN(2, J.nmsg);
    for (int k = 0; k < n; k++) {
        int i = J.nmsg - n + k; int nova = J.msg_acao[i] == J.acao;
        est_cor(cr, nova ? "#ffffff" : "#9fb3c8", 1);
        est_texto(cr, J.msg[i], 12, H - MSGH + 24 + k * 26, 16, nova, 0, MAPW - 24);
    }
    cairo_restore(cr);
}
static void botao_lateral(double x, double y, double w, double h, const char *glifo, const char *rot, int ativo, int z) {
    if (ativo) { est_cor(cr, T.destaque, 1); est_ret(cr, x, y, w, h, 14); cairo_fill(cr); }
    else est_cartao(cr, x, y, w, h, 0);
    const char *c = ativo ? "#ffffff" : T.texto;
    est_glifo(cr, glifo, x + w / 2, y + h / 2 - 12, 30, c, 1);
    est_cor(cr, c, 1); est_texto(cr, rot, x + w / 2, y + h / 2 + 26, 15, 1, 1, w - 10);
    zona(x, y, w, h, z);
}
enum { Z_FECHAR = 1, Z_MOCHILA, Z_ESPERAR, Z_MENU, Z_SLOT = 100, Z_MOCH_FECHAR = 120,
       Z_CONTINUAR = 130, Z_NOVO, Z_AJUDA, Z_SAIR, Z_VOLTAR = 140, Z_DENOVO = 150, Z_FIM_SAIR };
static void desenha_barra(void) {
    double x = MAPW;
    est_cor(cr, T.lateral, 1); cairo_rectangle(cr, x, 0, BARRA, H); cairo_fill(cr);
    est_cor(cr, T.texto2, 0.35); cairo_rectangle(cr, x, 0, 1, H); cairo_fill(cr);
    /* ✕ (salva e sai) */
    est_cor(cr, T.perigo, 1); est_ret(cr, W - 60, 8, 52, 40, 10); cairo_fill(cr);
    est_cor(cr, "#ffffff", 1); cairo_set_line_width(cr, 3); cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, W - 42, 20); cairo_line_to(cr, W - 26, 36); cairo_move_to(cr, W - 26, 20); cairo_line_to(cr, W - 42, 36); cairo_stroke(cr);
    zona(W - 66, 0, 66, 56, Z_FECHAR);
    char b[48];
    est_cor(cr, T.texto2, 1); est_texto(cr, "Andar", x + 12, 22, 12, 1, 0, 0);
    snprintf(b, sizeof b, "%d/%d", J.andar, ANDARES); est_cor(cr, T.texto, 1); est_texto(cr, b, x + 12, 46, 21, 1, 0, 70);
    /* vida */
    double bw = BARRA - 24, fr = J.hpmax ? (double)J.hp / J.hpmax : 0;
    est_cor(cr, T.texto2, 1); est_texto(cr, "Vida", x + 12, 74, 12, 1, 0, 0);
    snprintf(b, sizeof b, "%d/%d", J.hp, J.hpmax); est_cor(cr, T.texto, 1); est_texto(cr, b, x + BARRA - 12, 74, 15, 1, 2, 80);
    est_cor(cr, T.texto2, 0.25); est_ret(cr, x + 12, 82, bw, 16, 8); cairo_fill(cr);
    if (fr > 0) { est_cor(cr, fr > 0.5 ? "#43a047" : fr > 0.25 ? "#fb8c00" : "#e53935", 1); est_ret(cr, x + 12, 82, MAX(16, bw * fr), 16, 8); cairo_fill(cr); }
    snprintf(b, sizeof b, "Nível %d", J.nivel); est_cor(cr, T.texto, 1); est_texto(cr, b, x + 12, 122, 14, 1, 0, bw);
    if (J.saciedade <= 150) { est_cor(cr, J.saciedade ? "#fb8c00" : "#e53935", 1); est_texto(cr, J.saciedade ? "Com fome" : "Faminto!", x + 12, 144, 14, 1, 0, bw); }
    /* botões: dividem o resto da altura (≥ 64 px cada) */
    double y0 = 156, g = 10, h = (H - 8 - y0 - 2 * g) / 3; if (h < 64) h = 64;
    botao_lateral(x + 10, y0, BARRA - 20, h, "sacola", "Mochila", tela == 1, Z_MOCHILA);
    botao_lateral(x + 10, y0 + h + g, BARRA - 20, h, "ampulheta", "Esperar", 0, Z_ESPERAR);
    botao_lateral(x + 10, y0 + 2 * (h + g), BARRA - 20, h, "pontos", "Menu", tela == 2 || tela == 3, Z_MENU);
}
static void painel(double *px, double *py, double w, double h) {   /* cartão escuro centrado no mapa */
    *px = (MAPW - w) / 2; *py = (H - h) / 2; if (*py < 8) *py = 8;
    est_cor(cr, "#000000", 0.5); cairo_rectangle(cr, 0, 0, MAPW, H); cairo_fill(cr);
    est_cor(cr, "#101820", 1); est_ret(cr, *px, *py, w, h, 16); cairo_fill(cr);
    est_cor(cr, "#ffffff", 0.12); cairo_set_line_width(cr, 1.5); est_ret(cr, *px + 0.75, *py + 0.75, w - 1.5, h - 1.5, 16); cairo_stroke(cr);
}
static void desenha_mochila(void) {
    est_cor(cr, "#101820", 1); cairo_rectangle(cr, 0, 0, MAPW, H); cairo_fill(cr);
    est_cor(cr, "#ffffff", 1); est_texto(cr, "Mochila", 16, 34, 20, 1, 0, 0);
    {   /* retorno da última tentativa (ex.: "vida já está cheia"); senão, a dica */
        int m = J.nmsg - 1, nova = m >= 0 && J.msg_acao[m] == J.acao;
        est_cor(cr, nova ? "#ffd54a" : "#9fb3c8", 1); est_texto(cr, nova ? J.msg[m] : "Toque num item para usar", 130, 33, 14, nova, 0, MAPW - 290);
    }
    est_pilula(cr, MAPW - 130, 8, 118, 40, "Fechar", "#5b7894", 0, 15); zona(MAPW - 136, 0, 136, 56, Z_MOCH_FECHAR);
    char b[64];
    /* equipados */
    double ey = 58, ew = (MAPW - 36) / 2.0;
    for (int k = 0; k < 2; k++) {
        int t = k ? J.escudo : J.arma; double ex = 12 + k * (ew + 12);
        est_cor(cr, "#ffffff", 0.07); est_ret(cr, ex, ey, ew, 62, 12); cairo_fill(cr);
        if (t) desenha_item(t, ex + 8, ey + 7, CEL);
        est_cor(cr, "#9fb3c8", 1); est_texto(cr, k ? "Escudo" : "Arma", ex + 66, ey + 24, 13, 0, 0, ew - 74);
        if (!t) snprintf(b, sizeof b, "%s", k ? "nenhum" : "punhos");
        else if (k) snprintf(b, sizeof b, "%s (def. %d)", ITEM[t].nome, ITEM[t].a);
        else snprintf(b, sizeof b, "%s (%d-%d)", ITEM[t].nome, ITEM[t].a, ITEM[t].b);
        est_cor(cr, "#ffffff", 1); est_texto(cr, b, ex + 66, ey + 48, 15, 1, 0, ew - 74);
    }
    /* 12 espaços: 3 colunas × 4 linhas */
    double gy = 132, cw = (MAPW - 12 - 3 * 10) / 3.0 + 0, ch = (H - gy - 8 - 3 * 8) / 4.0; if (ch < 64) ch = 64;
    for (int i = 0; i < MOCH; i++) {
        double cx = 12 + (i % 3) * (cw + 10), cy = gy + (i / 3) * (ch + 8);
        est_cor(cr, "#ffffff", i < J.nmoch ? 0.1 : 0.04); est_ret(cr, cx, cy, cw, ch, 12); cairo_fill(cr);
        if (i >= J.nmoch) continue;
        int t = J.mochila[i];
        desenha_item(t, cx + 6, cy + (ch - CEL) / 2, CEL);
        if (J.qtd[i] > 1) {   /* quantidade empilhada */
            char q[16]; snprintf(q, sizeof q, "×%d", J.qtd[i]);
            est_cor(cr, T.destaque, 1); est_ret(cr, cx + 24, cy + ch / 2 + 8, 30, 22, 11); cairo_fill(cr);
            est_cor(cr, "#ffffff", 1); est_texto(cr, q, cx + 39, cy + ch / 2 + 24, 13, 1, 1, 28);
        }
        snprintf(b, sizeof b, "%s", ITEM[t].nome); b[0] = (char)(b[0] >= 'a' && b[0] <= 'z' ? b[0] - 32 : b[0]);
        est_cor(cr, "#ffffff", 1); est_texto(cr, b, cx + 60, cy + ch / 2 - 4, 15, 1, 0, cw - 66);
        const char *dsc = b;
        switch (ITEM[t].classe) {
        case C_ARMA: snprintf(b, sizeof b, "Dano %d-%d%s", ITEM[t].a, ITEM[t].b, ITEM[t].b > ITEM[J.arma].b ? "  ▲" : ""); break;
        case C_ESCUDO: snprintf(b, sizeof b, "Defesa %d%s", ITEM[t].a, (!J.escudo || ITEM[t].a > ITEM[J.escudo].a) ? "  ▲" : ""); break;
        default: dsc = t == I_CURA ? "Cura a vida" : t == I_VIGOR ? "+4 vida máxima" : "Mata a fome";
        }
        est_cor(cr, "#9fb3c8", 1); est_texto(cr, dsc, cx + 60, cy + ch / 2 + 18, 13, 0, 0, cw - 66);
        zona(cx, cy, cw, ch, Z_SLOT + i);
    }
    if (!J.nmoch) { est_cor(cr, "#9fb3c8", 1); est_texto(cr, "A mochila está vazia", MAPW / 2.0, gy + 60, 16, 0, 1, 0); }
}
static void botao_painel(double x, double y, double w, const char *rot, const char *cor, int z) {
    est_pilula(cr, x, y, w, 52, rot, cor, 0, 17); zona(x, y - 4, w, 60, z);
}
static void desenha_menu(void) {
    double x, y, w = 330, h = 336; painel(&x, &y, w, h);
    est_cor(cr, "#ffffff", 1); est_texto(cr, "Masmorra", x + w / 2, y + 40, 22, 1, 1, 0);
    char b[64]; snprintf(b, sizeof b, "Recorde: %d pontos (andar %d)", rec_pontos, MAX(1, rec_andar));
    est_cor(cr, "#9fb3c8", 1); est_texto(cr, b, x + w / 2, y + 68, 13, 0, 1, w - 30);
    double bx = x + 35, bw = w - 70;
    botao_painel(bx, y + 86, bw, "Continuar", T.ok, Z_CONTINUAR);
    botao_painel(bx, y + 146, bw, confirma_novo ? "Toque de novo: recomeçar" : "Novo jogo", confirma_novo ? T.perigo : "#5b7894", Z_NOVO);
    botao_painel(bx, y + 206, bw, "Como jogar", "#5b7894", Z_AJUDA);
    botao_painel(bx, y + 266, bw, "Salvar e sair", "#8a6d3b", Z_SAIR);
}
static void desenha_ajuda(void) {
    double x, y, w = MIN(600, MAPW - 20), h = MIN(H - 16, 420); painel(&x, &y, w, h);
    est_cor(cr, "#ffffff", 1); est_texto(cr, "Como jogar", x + 24, y + 38, 20, 1, 0, 0);
    static const char *L[] = {
        "Toque no chão: o herói anda até lá.",
        "Toque num monstro: o herói vai até ele e ataca.",
        "Passe por cima de um item para pegar.",
        "Toque na escada para descer.",
        "Mochila: toque no item para usar ou equipar.",
        "Esperar: passa 1 turno. Segure: descansa.",
        "No 5º andar, pegue o Amuleto da Brisa!"};
    for (int i = 0; i < 7; i++) {
        est_cor(cr, T.destaque, 1); cairo_arc(cr, x + 32, y + 72 + i * 38 - 6, 5, 0, 2 * M_PI); cairo_fill(cr);
        est_cor(cr, "#e6eef6", 1); est_texto(cr, L[i], x + 46, y + 72 + i * 38, 16, 0, 0, w - 64);
    }
    botao_painel(x + (w - 200) / 2, y + h - 66, 200, "Voltar", T.ok, Z_VOLTAR);
}
static void desenha_fim(void) {
    double x, y, w = MIN(460, MAPW - 20), h = 380; painel(&x, &y, w, h);
    int venceu = J.estado == 2;
    if (venceu) desenha_amuleto(x + w / 2 - 40, y + 14, 80); else tile_tam(T_TUMULO, x + w / 2 - 40, y + 14, 80);
    est_cor(cr, venceu ? "#ffd54a" : "#ffffff", 1); est_texto(cr, venceu ? "Você venceu!" : "Fim de jogo", x + w / 2, y + 124, 24, 1, 1, w - 30);
    est_cor(cr, "#b8c6d4", 1); est_texto(cr, J.causa, x + w / 2, y + 152, 15, 0, 1, w - 30);
    char b[80];
    const char *rot[4] = {"Andar", "Nível", "Monstros", "Turnos"}; int val[4] = {J.andar, J.nivel, J.mortes, J.turno};
    for (int k = 0; k < 4; k++) {
        double cx = x + 20 + (w - 40) * (k + 0.5) / 4;
        est_cor(cr, "#9fb3c8", 1); est_texto(cr, rot[k], cx, y + 186, 12, 0, 1, 0);
        snprintf(b, sizeof b, "%d", val[k]); est_cor(cr, "#ffffff", 1); est_texto(cr, b, cx, y + 212, 20, 1, 1, 0);
    }
    snprintf(b, sizeof b, recorde_novo ? "%d pontos: novo recorde!" : "%d pontos (recorde %d)", pontos_partida, rec_pontos);
    est_cor(cr, recorde_novo ? "#ffd54a" : "#b8c6d4", 1); est_texto(cr, b, x + w / 2, y + 246, 16, 1, 1, w - 30);
    botao_painel(x + 30, y + h - 78, w - 180, "Jogar de novo", T.ok, Z_DENOVO);
    botao_painel(x + w - 140, y + h - 78, 110, "Sair", "#5b7894", Z_FIM_SAIR);
}
static void descarrega(void) { cairo_surface_flush(sup); if (d) XFlush(d); }
static void desenha(void) {
    cairo_push_group(cr); zonas_limpa(); tema_carrega();
    MAPW = W - BARRA;
    desenha_mapa(); desenha_barra();
    if (J.estado) desenha_fim();
    else if (tela == 1) desenha_mochila();
    else if (tela == 2) desenha_menu();
    else if (tela == 3) desenha_ajuda();
    cairo_pop_group_to_source(cr); cairo_paint(cr); descarrega();
}

/* ---------- toque ---------- */
static void acao_zona(int z) {
    if (z != Z_NOVO) confirma_novo = 0;
    if (z == Z_FECHAR || z == Z_SAIR || z == Z_FIM_SAIR) { sair = 1; return; }
    if (J.estado) { if (z == Z_DENOVO) novo_jogo(rnd() ^ (uint32_t)time(NULL)); return; }
    switch (z) {
    case Z_MOCHILA: tela = tela == 1 ? 0 : 1; andando = 0; inicio_acao(); break;
    case Z_ESPERAR: tela = 0; andando = 0; espera(1); break;
    case Z_MENU: tela = tela == 2 || tela == 3 ? 0 : 2; andando = 0; break;
    case Z_MOCH_FECHAR: case Z_CONTINUAR: case Z_VOLTAR: tela = z == Z_VOLTAR ? 2 : 0; break;
    case Z_NOVO: if (confirma_novo) novo_jogo(rnd() ^ (uint32_t)time(NULL)); else confirma_novo = 1; break;
    case Z_AJUDA: tela = 3; break;
    default: if (z >= Z_SLOT && z < Z_SLOT + MOCH && tela == 1) usa(z - Z_SLOT);
    }
}
/* toque completo (apertou em (x,y) com a zona z e soltou perto) */
static void solta(int z, int x, int y) {
    if (z >= 0) { acao_zona(z); return; }
    if (tela || J.estado || x >= MAPW || x < 0 || y < 0) return;
    tocou_casa((x + cam_x) / CEL, (y + cam_y) / CEL);
}
static void descansa(void) { tela = 0; andando = 0; espera(200); }

/* ---------- prévia PNG (no PC, sem X) ---------- */
static void poe_perto(int tipo, int dist_) {   /* põe um monstro numa casa livre perto do herói */
    for (int r = dist_; r <= 6; r++) for (int k = 0; k < 8; k++) {
        int x = J.hx + DX8[k] * r, y = J.hy + DY8[k] * r;
        if (x > 0 && y > 0 && x < MW && y < MH && casa_livre(x, y) && vis[y][x]) { poe_monstro(tipo, x, y); J.mon[J.nmon - 1].acordado = 12; return; }
    }
}
static int previa(const char *png, const char *cena) {
    tema_carrega(); W = 800; H = 480; MAPW = W - BARRA;
    sup = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H); cr = cairo_create(sup); carrega_folha(sup);
    rec_pontos = 740; rec_andar = 4;
    if (!cena) cena = "inicio";
    novo_jogo(12345);
    desenha();
    if (!strcmp(cena, "andando")) {   /* toca numa casa distante e para no meio do caminho */
        bfs(J.hx, J.hy, 1, 0, -1, -1); int bx = J.hx, by = J.hy;
        for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) if (dist[y][x] > dist[by][bx] && vis[y][x] && abs(x - J.hx) <= 6 && abs(y - J.hy) <= 4) { bx = x; by = y; }
        tocou_casa(bx, by); for (int i = 0; i < 2 && andando; i++) passo_auto();
    } else if (!strcmp(cena, "combate")) {
        poe_perto(M_RATO, 1); poe_perto(M_MORCEGO, 3); fov();
        for (int i = 0; i < 2; i++) for (int m = 0; m < J.nmon; m++) if (J.mon[m].tipo == M_RATO && vis[J.mon[m].y][J.mon[m].x]) { tocou_casa(J.mon[m].x, J.mon[m].y); break; }
    } else if (!strcmp(cena, "mochila")) {
        int add[] = {I_ESPADA, I_ESC_MADEIRA, I_VIGOR, I_MACHADO}; for (int i = 0; i < 4; i++) { J.mochila[J.nmoch] = add[i]; J.qtd[J.nmoch++] = 1; } J.qtd[0] = 3; J.qtd[1] = 2; inicio_acao();
        tela = 1;
    } else if (!strcmp(cena, "menu")) tela = 2;
    else if (!strcmp(cena, "ajuda")) tela = 3;
    else if (!strcmp(cena, "fim")) { J.andar = 3; J.nivel = 3; J.mortes = 14; J.turno = 612; poe_perto(M_ARANHA, 1); fov(); fim_de_jogo(0, "Derrotado por uma aranha"); }
    else if (!strcmp(cena, "vitoria")) { J.andar = 5; J.nivel = 7; J.mortes = 41; J.turno = 2210; fim_de_jogo(1, "Saiu com o Amuleto da Brisa"); }
    else if (!strcmp(cena, "fome")) { J.saciedade = 120; J.hp = 6; msg("Você está com fome."); }
    desenha(); cairo_surface_write_to_png(sup, png);
    cairo_destroy(cr); cairo_surface_destroy(sup); if (folha48) cairo_surface_destroy(folha48); if (folha16) cairo_surface_destroy(folha16);
    return 0;
}

/* ---------- X ---------- */
static int erro_io(Display *dp) { (void)dp; if (!J.estado) salva(); _exit(0); return 0; }   /* o X caiu: salva antes de sair */
static void ao_terminar(int s) { (void)s; termina = 1; }
int main(void) {
    const char *png = getenv("MASMORRA_PNG");
    if (png) return previa(png, getenv("MASMORRA_CENA"));
    if (!(d = XOpenDisplay(NULL))) return 1;
    tema_carrega();
    if (est_ja_aberto(d, "masmorra")) return 0;
    scr = DefaultScreen(d); W = DisplayWidth(d, scr); H = DisplayHeight(d, scr);
    win = XCreateSimpleWindow(d, RootWindow(d, scr), 0, 0, W, H, 0, 0, BlackPixel(d, scr));
    est_janela_app(d, win, "Masmorra", "masmorra");
    {   /* jogo: tela cheia (o ✕ fica na barra lateral) */
        Atom st = XInternAtom(d, "_NET_WM_STATE", False), fs = XInternAtom(d, "_NET_WM_STATE_FULLSCREEN", False);
        XChangeProperty(d, win, st, XA_ATOM, 32, PropModeReplace, (unsigned char *)&fs, 1);
    }
    XSelectInput(d, win, ExposureMask | ButtonPressMask | ButtonReleaseMask | StructureNotifyMask | KeyPressMask);
    XMapRaised(d, win);
    sup = cairo_xlib_surface_create(d, win, DefaultVisual(d, scr), W, H); cr = cairo_create(sup);
    carrega_folha(sup);
    caminhos(); le_recorde();
    if (!carrega()) novo_jogo((uint32_t)time(NULL) ^ ((uint32_t)getpid() << 16));
    else { fov(); inicio_acao(); msg("Bem-vindo de volta! Andar %d", J.andar); }
    XSetIOErrorHandler(erro_io);
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = ao_terminar;
    sigaction(SIGTERM, &sa, NULL); sigaction(SIGHUP, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    int alvo = -1, px = 0, py = 0, apertado = 0, segurou = 0; double t_aperto = 0, prox_passo = 0;
    while (!sair && !termina) {
        if (!XPending(d)) {
            double t = agora(), prazo = 0; int tem_prazo = 0;
            if (andando) { tem_prazo = 1; prazo = prox_passo; }
            else if (apertado && alvo == Z_ESPERAR && !segurou) { tem_prazo = 1; prazo = t_aperto + SEGURA_S; }
            if (tem_prazo && prazo <= t) {   /* temporizador venceu: próximo passo ou "segurou Esperar" */
                if (andando) { passo_auto(); prox_passo = t + PASSO_S; }
                else { segurou = 1; descansa(); }
                desenha(); continue;
            }
            fd_set fs; FD_ZERO(&fs); FD_SET(ConnectionNumber(d), &fs);
            double f = prazo - t; struct timeval tv = {(long)f, (long)((f - (long)f) * 1e6)};
            select(ConnectionNumber(d) + 1, &fs, NULL, NULL, tem_prazo ? &tv : NULL);   /* parado: dorme até o próximo evento */
            continue;
        }
        XEvent e; XNextEvent(d, &e);
        if (est_pediu_fechar(&e)) break;
        if (e.type == Expose && e.xexpose.count == 0) desenha();
        else if (e.type == ConfigureNotify && (e.xconfigure.width != W || e.xconfigure.height != H)) {
            W = e.xconfigure.width; H = e.xconfigure.height; cairo_xlib_surface_set_size(sup, W, H); desenha();
        } else if (e.type == KeyPress) {
            KeySym k = XLookupKeysym(&e.xkey, 0); int dx = 0, dy = 0;
            if (k == XK_Escape) { if (tela) { tela = 0; desenha(); } else break; continue; }
            if (k == XK_Up || k == XK_KP_8) dy = -1; else if (k == XK_Down || k == XK_KP_2) dy = 1;
            else if (k == XK_Left || k == XK_KP_4) dx = -1; else if (k == XK_Right || k == XK_KP_6) dx = 1;
            else if (k == XK_KP_7) dx = dy = -1; else if (k == XK_KP_9) { dx = 1; dy = -1; } else if (k == XK_KP_1) { dx = -1; dy = 1; } else if (k == XK_KP_3) dx = dy = 1;
            else if (k == XK_space || k == XK_KP_5) { if (!tela) espera(1); desenha(); continue; }
            else if (k == XK_i) { acao_zona(Z_MOCHILA); desenha(); continue; }
            else continue;
            if (!tela && !J.estado) { andando = 0; tocou_casa(J.hx + dx, J.hy + dy); andando = 0; desenha(); }
        } else if (e.type == ButtonPress && e.xbutton.button == 1) {
            andando = 0;   /* qualquer toque interrompe a caminhada */
            px = e.xbutton.x; py = e.xbutton.y; alvo = zona_em(px, py); apertado = 1; segurou = 0; t_aperto = agora();
            if (alvo >= 0) est_realca(cr, sup, px, py);
            else if (!tela && !J.estado && px < MAPW) { toque_cx = (px + cam_x) / CEL; toque_cy = (py + cam_y) / CEL; desenha(); }
            descarrega();
        } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
            int z = zona_em(e.xbutton.x, e.xbutton.y), mx = e.xbutton.x - px, my = e.xbutton.y - py;
            apertado = 0; toque_cx = -1;
            if (segurou) { segurou = 0; alvo = -1; desenha(); continue; }   /* já descansou ao segurar */
            /* ação no soltar: mesma zona do apertar; no mapa, vale a casa do apertar (o dedo deriva ao soltar) */
            if (alvo >= 0 ? z == alvo : mx * mx + my * my < 48 * 48) solta(alvo, px, py);
            alvo = -1;
            if (andando) prox_passo = agora() + PASSO_S;
            desenha();
        }
    }
    if (!J.estado) salva();
    cairo_destroy(cr); cairo_surface_destroy(sup);
    if (folha48) cairo_surface_destroy(folha48);
    if (folha16) cairo_surface_destroy(folha16);
    XDestroyWindow(d, win); XCloseDisplay(d);
    return 0;
}
