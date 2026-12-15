/*
 * Brisa Masmorra 2.0 (15/12): RPG de masmorra por turnos (estilo Pixel Dungeon), nativo (C + cairo + estacao.h),
 * feito para o toque e para o A13. v1 aprovada pelo Alan em 15/12; a v2 traz o que ele pediu:
 * - evolução: XP → "Subiu para o nível N!" com escolha de 1 entre 3 melhorias; ficha do herói (toque no herói ou na vida);
 * - ouro (chão, monstros, baús) e o mercador nos andares 2, 4 e 6 (abas Comprar/Vender, confirmar);
 * - 8 andares; baús (às vezes um mímico!); pergaminhos, anéis e armaduras; monstros com habilidades simples
 *   (veneno, rápido, esquiva, ataque à distância); largar itens; arrastar o dedo rola o mapa; diário rolável.
 * Toque: casa = anda até lá (para se aparecer inimigo ou se apanhar); monstro = vai e ataca; baú/mercador = vai e abre;
 * itens e ouro são pegos ao passar por cima; escada = desce; no próprio herói = pega/desce/abre a ficha.
 * Barra lateral: andar, vida, nível/XP, ouro, estado; Mochila, Esperar (segurar = descansar), Menu; ✕ salva e sai.
 * Leve: só redesenha em evento (select sem prazo quando parado); passos a cada 110 ms só enquanto anda.
 * Salva ao sair e a cada andar em ~/.estacao/masmorra.salvo (versão no arquivo: o salvo da v1 vira jogo novo com aviso);
 * recorde em ~/.estacao/masmorra.recorde. Arte: Kenney "Tiny Dungeon" 1.0 (CC0), /usr/share/masmorra/tiles.png.
 * Prévia no PC: MASMORRA_PNG=saida.png MASMORRA_CENA=<cena> (lista em previa()).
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
#define NDIARIO 40      /* mensagens guardadas (diário) */
#define NEST 6          /* estoque do mercador */
#define ANDARES 8
#define BARRA 150       /* largura da barra lateral */
#define MSGH 58         /* faixa de mensagens (2 linhas) */
#define RAIO 8          /* alcance da visão */
#define VERSAO_SALVO 2
#define MAGIA 0x4d41534dU
#define PASSO_S 0.11    /* intervalo entre passos andando */
#define SEGURA_S 0.6    /* segurar "Esperar" = descansar */
#define ARRASTO 20      /* px: a partir daqui o toque vira arrasto (rola o mapa / o diário) */

enum { PAREDE, CHAO, ESCADA };
enum { I_NADA, I_CURA, I_VIGOR, I_PAO, I_P_MAPA, I_P_TELE, I_P_FOGO,
       I_ADAGA, I_ESPCURTA, I_ESPADA, I_MACHADO, I_MARTELO, I_FLAMEJANTE, I_MACHADO2,
       I_ESC_MADEIRA, I_ESC_FERRO, I_COURO, I_MALHA, I_PLACAS, I_ANEL_FORCA, I_ANEL_PROT, I_ANEL_VIDA,
       I_AMULETO, I_OURO, I_BAU, NITENS };
enum { C_CONSUMO, C_PERGAMINHO, C_ARMA, C_ESCUDO, C_ARMADURA, C_ANEL, C_AMULETO, C_OURO, C_BAU };
enum { D_AMULETO = -2, D_PERG = -3, D_ANEL = -4, D_ARMADURA = -5, D_OURO = -6 };   /* desenhados em cairo */
typedef struct { const char *nome; char gen; int tile; const char *cor; int classe, a, b, andar, valor; } DefItem;
/* a-b: dano (arma); a: defesa (escudo, armadura); andar: a partir de qual aparece; valor: preço no mercador */
static const DefItem ITEM[NITENS] = {
    {"nada", 'o', -1, NULL, C_CONSUMO, 0, 0, 99, 0},
    {"poção de cura", 'a', 115, NULL, C_CONSUMO, 0, 0, 1, 15},
    {"poção de vigor", 'a', 116, NULL, C_CONSUMO, 0, 0, 2, 45},
    {"pão", 'o', 66, NULL, C_CONSUMO, 0, 0, 1, 8},
    {"pergaminho do mapa", 'o', D_PERG, "#4f9a2f", C_PERGAMINHO, 0, 0, 1, 20},
    {"pergaminho de teleporte", 'o', D_PERG, "#8b5cf6", C_PERGAMINHO, 0, 0, 2, 25},
    {"pergaminho de fogo", 'o', D_PERG, "#e0552e", C_PERGAMINHO, 0, 0, 3, 35},
    {"adaga", 'a', 103, NULL, C_ARMA, 1, 4, 1, 8},
    {"espada curta", 'a', 104, NULL, C_ARMA, 2, 6, 1, 20},
    {"espada", 'a', 106, NULL, C_ARMA, 3, 8, 2, 45},
    {"machado", 'o', 119, NULL, C_ARMA, 4, 10, 3, 80},
    {"martelo de guerra", 'o', 117, NULL, C_ARMA, 5, 13, 5, 130},
    {"espada flamejante", 'a', 107, NULL, C_ARMA, 6, 15, 6, 200},
    {"machado duplo", 'o', 118, NULL, C_ARMA, 8, 17, 7, 280},
    {"escudo de madeira", 'o', 101, NULL, C_ESCUDO, 1, 0, 1, 20},
    {"escudo de ferro", 'o', 102, NULL, C_ESCUDO, 2, 0, 3, 70},
    {"armadura de couro", 'a', D_ARMADURA, "#a0673a", C_ARMADURA, 1, 0, 1, 25},
    {"cota de malha", 'a', D_ARMADURA, "#8d99a6", C_ARMADURA, 2, 0, 3, 70},
    {"armadura de placas", 'a', D_ARMADURA, "#5b8dd6", C_ARMADURA, 4, 0, 6, 180},
    {"anel de força", 'o', D_ANEL, "#e53935", C_ANEL, 2, 0, 3, 120},
    {"anel de proteção", 'o', D_ANEL, "#1e88e5", C_ANEL, 2, 0, 4, 120},
    {"anel da vida", 'o', D_ANEL, "#43a047", C_ANEL, 0, 0, 5, 120},
    {"Amuleto da Brisa", 'o', D_AMULETO, NULL, C_AMULETO, 0, 0, 99, 0},
    {"ouro", 'o', D_OURO, NULL, C_OURO, 0, 0, 99, 0},
    {"baú", 'o', 89, NULL, C_BAU, 0, 0, 99, 0},
};
enum { M_RATO, M_MORCEGO, M_GOSMA, M_ARANHA, M_GOBLIN, M_FANTASMA, M_BRUXO, M_OGRO, M_MIMICO, M_DEMONIO, NMONS };
typedef struct { const char *nome; char gen; int tile, hp, dmin, dmax, def, acerto, xp; const char *verbo; } DefMon;
static const DefMon MON[NMONS] = {
    {"rato", 'o', 123, 5, 1, 3, 0, 60, 1, "mordeu"},
    {"morcego", 'o', 120, 6, 1, 4, 0, 65, 2, "mordeu"},        /* voa meio sem rumo */
    {"gosma", 'a', 108, 12, 2, 5, 1, 65, 4, "queimou"},        /* lenta: age um turno sim, outro não */
    {"aranha", 'a', 122, 11, 1, 4, 1, 70, 6, "picou"},         /* veneno */
    {"goblin", 'o', 112, 14, 2, 6, 1, 70, 7, "cortou"},        /* rápido: age 2 vezes em metade dos turnos */
    {"fantasma", 'o', 121, 16, 3, 7, 1, 75, 9, "assombrou"},   /* esquiva 30% dos golpes */
    {"bruxo", 'o', 111, 18, 3, 7, 1, 70, 11, "golpeou"},       /* lança faíscas de longe */
    {"ogro", 'o', 109, 26, 4, 9, 2, 65, 13, "esmagou"},
    {"mímico", 'o', 92, 20, 3, 8, 2, 75, 10, "mordeu"},        /* o baú que morde */
    {"demônio", 'o', 110, 70, 6, 12, 3, 80, 40, "golpeou"},    /* chefe, guarda o amuleto */
};
static const int SORTEIO[ANDARES][3] = {   /* monstros de cada andar */
    {M_RATO, M_RATO, M_MORCEGO}, {M_RATO, M_MORCEGO, M_GOSMA}, {M_MORCEGO, M_GOSMA, M_ARANHA},
    {M_GOSMA, M_ARANHA, M_GOBLIN}, {M_ARANHA, M_GOBLIN, M_FANTASMA}, {M_GOBLIN, M_FANTASMA, M_BRUXO},
    {M_FANTASMA, M_BRUXO, M_OGRO}, {M_BRUXO, M_OGRO, M_OGRO}};
static int tem_mercador(int andar) { return andar == 2 || andar == 4 || andar == 6; }
#define T_HEROI 97
#define T_TUMULO 65
#define T_MERCADOR 86
enum { O_VIDA = 1, O_FORCA, O_DEFESA, O_PRECISAO, O_CRITICO, NOPC };   /* melhorias ao subir de nível */

typedef struct { int tipo, x, y, hp, acordado; } Monstro;
typedef struct { int tipo, x, y, n; } ItemChao;   /* n: moedas (ouro) ou 1 = mímico (baú) */
typedef struct {   /* tudo o que vai para o arquivo salvo */
    uint32_t magia, versao, tamanho, rng;
    int andar, estado;   /* estado: 0 jogando, 1 morreu, 2 venceu */
    unsigned char mapa[MH][MW], visto[MH][MW];
    int hx, hy, hp, hpmax, nivel, xp, saciedade;
    int forca, def_base, precisao, critico;
    int equip[4];                          /* arma, escudo, armadura, anel */
    int mochila[MOCH], qtd[MOCH], nmoch;   /* consumíveis iguais empilham (qtd) */
    int ouro, veneno, escolhas, opcoes[3];
    int mx, my, estoque[NEST];             /* mercador (mx < 0: não há) */
    Monstro mon[MAXM]; int nmon;
    ItemChao it[MAXI]; int nit;
    int turno, mortes, acao, ouro_total;
    char causa[64];
    char msg[NDIARIO][96]; int msg_acao[NDIARIO], nmsg;
} Jogo;
static Jogo J;

/* ---------- estado da tela (não salvo) ---------- */
static Display *d; static Window win; static int W = 800, H = 480, scr;
static cairo_surface_t *sup, *folha16, *folha48; static cairo_t *cr;
static unsigned char vis[MH][MW];
static int MAPW = 800 - BARRA, cam_x, cam_y, pan_x, pan_y;
enum { T_JOGO, T_MOCHILA, T_MENU, T_AJUDA, T_LOJA, T_FICHA, T_DIARIO, T_AVISO };
static int tela, aba, sel = -1, modo_largar, rolagem;   /* aba da loja: 0 comprar, 1 vender; sel: cartão escolhido */
static int confirma_novo, sair;
static char aviso[160];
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
    static char b[4][48]; static int k; k = (k + 1) & 3;
    snprintf(b[k], sizeof b[k], "%s %s", ITEM[t].gen == 'a' ? "a" : "o", ITEM[t].nome); return b[k];
}
static const char *um_i(int t) { static char b[2][48]; static int k; k ^= 1; snprintf(b[k], sizeof b[k], "%s %s", ITEM[t].gen == 'a' ? "uma" : "um", ITEM[t].nome); return b[k]; }
static void maiuscula(char *s) { if (s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 32); }
static void msg(const char *fmt, ...) {
    if (J.nmsg == NDIARIO) { memmove(J.msg[0], J.msg[1], sizeof J.msg[0] * (NDIARIO - 1)); memmove(J.msg_acao, J.msg_acao + 1, sizeof J.msg_acao[0] * (NDIARIO - 1)); J.nmsg--; }
    va_list ap; va_start(ap, fmt); vsnprintf(J.msg[J.nmsg], sizeof J.msg[0], fmt, ap); va_end(ap);
    J.msg_acao[J.nmsg++] = J.acao;
}
static void efeito(int x, int y, const char *cor, const char *fmt, ...) {
    if (nefe >= 16) return;
    efe[nefe].x = x; efe[nefe].y = y; efe[nefe].cor = cor;
    va_list ap; va_start(ap, fmt); vsnprintf(efe[nefe].t, sizeof efe[nefe].t, fmt, ap); va_end(ap); nefe++;
}
static void inicio_acao(void) { J.acao++; nefe = 0; }

/* ---------- atributos do herói ---------- */
static int slot_de(int t) { switch (ITEM[t].classe) { case C_ARMA: return 0; case C_ESCUDO: return 1; case C_ARMADURA: return 2; case C_ANEL: return 3; } return -1; }
static int dano_min(void) { return (J.equip[0] ? ITEM[J.equip[0]].a : 1) + J.forca + (J.equip[3] == I_ANEL_FORCA ? 2 : 0); }
static int dano_max(void) { return (J.equip[0] ? ITEM[J.equip[0]].b : 2) + J.forca + (J.equip[3] == I_ANEL_FORCA ? 2 : 0); }
static int defesa(void) {
    return J.def_base + (J.equip[1] ? ITEM[J.equip[1]].a : 0) + (J.equip[2] ? ITEM[J.equip[2]].a : 0) + (J.equip[3] == I_ANEL_PROT ? 2 : 0);
}
static int xp_prox(void) { return 3 * J.nivel + J.nivel * J.nivel; }
static int preco_venda(int t) { return MAX(1, ITEM[t].valor / 2); }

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
static int item_ok(int t) { return t > 0 && t < NITENS; }
/* carrega o jogo salvo: 1 = carregou; 0 = não há/estragado; -1 = salvo de outra versão (v1) */
static int carrega(void) {
    FILE *f = fopen(arq_salvo, "rb"); if (!f) return 0;
    static Jogo t; memset(&t, 0, sizeof t); size_t n = fread(&t, 1, sizeof t, f); fclose(f);
    if (n >= 12 && t.magia == MAGIA && t.versao != VERSAO_SALVO) return -1;   /* outra versão: o formato mudou */
    if (n != sizeof t || t.magia != MAGIA || t.tamanho != sizeof t || t.estado) return 0;
    if (t.andar < 1 || t.andar > ANDARES || t.hx <= 0 || t.hy <= 0 || t.hx >= MW - 1 || t.hy >= MH - 1 || t.hp <= 0 || t.hpmax <= 0) return 0;
    if (t.nmon < 0 || t.nmon > MAXM || t.nit < 0 || t.nit > MAXI || t.nmoch < 0 || t.nmoch > MOCH || t.nmsg < 0 || t.nmsg > NDIARIO) return 0;
    if (t.escolhas < 0 || t.escolhas > 50 || t.ouro < 0) return 0;
    for (int i = 0; i < 4; i++) if (t.equip[i] && (!item_ok(t.equip[i]) || slot_de(t.equip[i]) != i)) return 0;
    for (int i = 0; i < 3; i++) if (t.opcoes[i] < 0 || t.opcoes[i] >= NOPC) return 0;
    for (int i = 0; i < NEST; i++) if (t.estoque[i] && !item_ok(t.estoque[i])) return 0;
    if (t.mx >= 0 && (t.mx >= MW || t.my < 0 || t.my >= MH)) return 0;
    for (int i = 0; i < t.nmon; i++) if (t.mon[i].tipo < 0 || t.mon[i].tipo >= NMONS || t.mon[i].x < 0 || t.mon[i].x >= MW || t.mon[i].y < 0 || t.mon[i].y >= MH) return 0;
    for (int i = 0; i < t.nit; i++) if (!item_ok(t.it[i].tipo) || t.it[i].x < 0 || t.it[i].x >= MW || t.it[i].y < 0 || t.it[i].y >= MH) return 0;
    for (int i = 0; i < t.nmoch; i++) if (!item_ok(t.mochila[i]) || t.qtd[i] < 1 || t.qtd[i] > 99) return 0;
    for (int i = 0; i < NDIARIO; i++) t.msg[i][sizeof t.msg[i] - 1] = 0;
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
static int bau_em(int x, int y) { int i = item_em(x, y); return i >= 0 && J.it[i].tipo == I_BAU ? i : -1; }
static int mercador_em(int x, int y) { return J.mx >= 0 && J.mx == x && J.my == y; }
static const int DX8[8] = {0, 1, 0, -1, 1, 1, -1, -1}, DY8[8] = {-1, 0, 1, 0, -1, 1, 1, -1};
static short fila_[MW * MH]; static short dist[MH][MW], pai[MH][MW];

/* BFS (custo 1 também na diagonal, como no Pixel Dungeon: aqui equivale ao A*) a partir de (x0,y0);
   so_visto: só por casas já vistas; bloqueia: 1 = monstros visíveis, baús e o mercador bloqueiam (menos o alvo);
   2 = só os monstros (baú no caminho é aberto; o mercador troca de lugar com o herói) */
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
            if (bloqueia && !(nx == ax && ny == ay)) {
                int m = monstro_em(nx, ny); if (m >= 0 && vis[ny][nx]) continue;
                if (bloqueia == 1 && (bau_em(nx, ny) >= 0 || mercador_em(nx, ny))) continue;
            }
            dist[ny][nx] = dist[cy][cx] + 1; pai[ny][nx] = (short)c; fila_[fim++] = ny * MW + nx;
        }
    }
}
/* próximo passo do herói até (ax,ay); 0 se não há caminho */
static int proximo_passo(int ax, int ay, int *px, int *py) {
    /* 1º pelo já visto, contornando baús e o mercador; sem rota (ex.: visto por uma quina, baú numa porta): pelo resto */
    static const int modos[4][2] = {{1, 1}, {0, 1}, {1, 2}, {0, 2}};
    for (int k = 0; k < 4; k++) { bfs(J.hx, J.hy, modos[k][0], modos[k][1], ax, ay); if (dist[ay][ax] >= 0) break; }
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
static int casa_livre(int x, int y) {
    return J.mapa[y][x] == CHAO && monstro_em(x, y) < 0 && item_em(x, y) < 0 && !(x == J.hx && y == J.hy) && !mercador_em(x, y);
}
static int casa_na_sala(const Sala *s, int *x, int *y) {
    for (int t = 0; t < 30; t++) { *x = sorteia(s->x, s->x + s->w - 1); *y = sorteia(s->y, s->y + s->h - 1); if (casa_livre(*x, *y)) return 1; }
    return 0;
}
static int hp_mon(int tipo) { return MON[tipo].hp + (J.andar - 1) * MON[tipo].hp / 10; }
static void poe_monstro(int tipo, int x, int y) {
    if (J.nmon >= MAXM) return;
    J.mon[J.nmon++] = (Monstro){tipo, x, y, hp_mon(tipo), 0};
}
static void poe_item(int tipo, int x, int y, int n) { if (J.nit < MAXI) J.it[J.nit++] = (ItemChao){tipo, x, y, n}; }
static int sorteia_equip(int de, int ate) {   /* arma/escudo/armadura/anel que aparecem entre os andares de..ate */
    int cand[NITENS], n = 0;
    for (int t = I_ESPCURTA; t <= I_ANEL_VIDA; t++) if (ITEM[t].andar >= de && ITEM[t].andar <= ate) cand[n++] = t;
    return n ? cand[sorteia(0, n - 1)] : I_ESPCURTA;
}
static int sorteia_item(void) {
    int r = sorteia(1, 100);
    if (r <= 26) return I_CURA;
    if (r <= 34) return J.andar >= 2 ? I_VIGOR : I_CURA;
    if (r <= 50) return I_PAO;
    if (r <= 62) { int p = sorteia(I_P_MAPA, I_P_FOGO); return ITEM[p].andar <= J.andar ? p : I_P_MAPA; }
    return sorteia_equip(MAX(1, J.andar - 3), J.andar);
}
static void gera_estoque(void) {
    J.estoque[0] = I_CURA; J.estoque[1] = J.andar >= 4 ? I_VIGOR : I_PAO; J.estoque[2] = sorteia(I_P_MAPA, I_P_FOGO);
    for (int k = 3; k < NEST; k++) {   /* equipamento melhor que o do andar: o motivo para juntar ouro */
        int t, rep = 0;
        do { t = sorteia_equip(J.andar - 1, J.andar + 2); rep = 0; for (int j = 3; j < k; j++) if (J.estoque[j] == t) rep = 1; } while (rep && sorteia(0, 9));
        J.estoque[k] = t;
    }
}
static void gera_andar(void) {
    memset(J.mapa, PAREDE, sizeof J.mapa); memset(J.visto, 0, sizeof J.visto); J.nmon = 0; J.nit = 0; J.mx = J.my = -1;
    memset(J.estoque, 0, sizeof J.estoque);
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
        poe_item(I_AMULETO, ex, ey, 0);
        int mx = ex, my = ey; for (int k = 0; k < 8; k++) if (casa_livre(ex + DX8[k], ey + DY8[k])) { mx = ex + DX8[k]; my = ey + DY8[k]; break; }
        poe_monstro(M_DEMONIO, mx, my);
    }
    if (tem_mercador(J.andar))   /* o mercador espera ao lado da entrada */
        for (int k = 0; k < 8; k++) { int x = J.hx + DX8[(k + 1) & 7] * 2, y = J.hy + DY8[(k + 1) & 7] * 2;
            if (x > 0 && y > 0 && x < MW - 1 && y < MH - 1 && casa_livre(x, y)) { J.mx = x; J.my = y; gera_estoque(); break; } }
    int nm = 3 + J.andar * 3 / 2;
    for (int i = 0; i < nm; i++) {
        int k = sorteia(0, ns - 1), x, y; if (k == ini) k = (k + 1) % ns;
        if (casa_na_sala(&s[k], &x, &y)) poe_monstro(SORTEIO[J.andar - 1][sorteia(0, 2)], x, y);
    }
    int ni = 3 + sorteia(0, 2), x, y;
    for (int i = 0; i < ni; i++) { int k = sorteia(0, ns - 1); if (casa_na_sala(&s[k], &x, &y)) poe_item(i == 0 ? I_PAO : sorteia_item(), x, y, 0); }
    for (int i = 0; i < 2; i++) { int k = sorteia(0, ns - 1); if (casa_na_sala(&s[k], &x, &y)) poe_item(I_OURO, x, y, sorteia(3, 8) * J.andar); }
    if (sorteia(1, 100) <= 70) {   /* um baú (do 3º andar em diante, às vezes um mímico) */
        int k = sorteia(0, ns - 1); if (casa_na_sala(&s[k], &x, &y)) poe_item(I_BAU, x, y, J.andar >= 3 && sorteia(1, 100) <= 18);
    }
}
static void novo_jogo(uint32_t semente) {
    memset(&J, 0, sizeof J);
    J.magia = MAGIA; J.versao = VERSAO_SALVO; J.tamanho = sizeof J; J.rng = semente ? semente : 1;
    J.andar = 1; J.hp = J.hpmax = 22; J.nivel = 1; J.saciedade = 900; J.equip[0] = I_ADAGA;
    J.precisao = 75; J.critico = 5;
    J.mochila[0] = I_CURA; J.mochila[1] = I_PAO; J.qtd[0] = J.qtd[1] = 1; J.nmoch = 2;
    gera_andar(); fov();
    tela = T_JOGO; andando = 0; nefe = 0; confirma_novo = 0; pan_x = pan_y = 0; sel = -1; modo_largar = 0;
    msg("Toque no chão para andar."); msg("Desça 8 andares e traga o Amuleto da Brisa!");
}

/* ---------- regras ---------- */
static void fim_de_jogo(int venceu, const char *causa) {
    J.estado = venceu ? 2 : 1; andando = 0; tela = T_JOGO;
    snprintf(J.causa, sizeof J.causa, "%s", causa);
    pontos_partida = J.andar * 100 + J.mortes * 10 + J.nivel * 20 + J.ouro_total / 2 + (venceu ? 1500 : 0);
    recorde_novo = pontos_partida > rec_pontos;
    if (recorde_novo) rec_pontos = pontos_partida;
    if (J.andar > rec_andar) rec_andar = J.andar;
    if (venceu) rec_vitorias++;
    grava_recorde(); salva();   /* salva() apaga o jogo salvo */
}
static void sorteia_opcoes(void) {   /* 3 melhorias diferentes entre as 5 */
    int v[NOPC - 1] = {O_VIDA, O_FORCA, O_DEFESA, O_PRECISAO, O_CRITICO};
    for (int i = NOPC - 2; i > 0; i--) { int j = sorteia(0, i), t = v[i]; v[i] = v[j]; v[j] = t; }
    for (int i = 0; i < 3; i++) J.opcoes[i] = v[i];
}
static void ganha_xp(int xp) {
    J.xp += xp;
    while (J.xp >= xp_prox()) {
        J.xp -= xp_prox(); J.nivel++; J.escolhas++;
        int c = MAX(3, J.hpmax / 4); J.hp = MIN(J.hpmax, J.hp + c);
        msg("Você subiu para o nível %d!", J.nivel); efeito(J.hx, J.hy, "#ffd54a", "Nível %d", J.nivel);
        andando = 0;
    }
    if (J.escolhas && !J.opcoes[0]) sorteia_opcoes();
}
static void escolhe(int k) {   /* aplica a melhoria escolhida na tela "Subiu de nível" */
    if (!J.escolhas || k < 0 || k > 2) return;
    switch (J.opcoes[k]) {
    case O_VIDA: J.hpmax += 8; J.hp += 8; msg("Vida máxima: %d", J.hpmax); break;
    case O_FORCA: J.forca++; msg("Força +1: dano %d-%d", dano_min(), dano_max()); break;
    case O_DEFESA: J.def_base++; msg("Defesa +1: agora %d", defesa()); break;
    case O_PRECISAO: J.precisao += 8; msg("Precisão: %d%%", MIN(97, J.precisao)); break;
    case O_CRITICO: J.critico += 6; msg("Crítico: %d%%", J.critico); break;
    }
    J.escolhas--;
    if (J.escolhas) sorteia_opcoes(); else memset(J.opcoes, 0, sizeof J.opcoes);
}
static void mata(int m) {
    Monstro *mo = &J.mon[m]; int t = mo->tipo, x = mo->x, y = mo->y;
    msg("Você derrotou %s!", nome_m(t, 0));
    J.mortes++;
    J.mon[m] = J.mon[--J.nmon];
    if (t != M_DEMONIO && sorteia(1, 100) <= 40) {   /* às vezes deixa moedas */
        int n = sorteia(2, 5) * J.andar; if (item_em(x, y) < 0) poe_item(I_OURO, x, y, n); else { J.ouro += n; J.ouro_total += n; }
    }
    ganha_xp(MON[t].xp);
}
static void fere_monstro(int m, int dano, const char *cor) {
    Monstro *mo = &J.mon[m]; mo->hp -= dano; mo->acordado = 12; efeito(mo->x, mo->y, cor, "-%d", dano);
}
static void heroi_ataca(int m) {
    Monstro *mo = &J.mon[m]; const DefMon *dm = &MON[mo->tipo];
    mo->acordado = 12;
    int ac = J.precisao - 8 * dm->def; ac = MAX(30, MIN(97, ac));
    if (sorteia(1, 100) > ac) { msg("Você errou %s", nome_m(mo->tipo, 0)); efeito(mo->x, mo->y, "#cfd8dc", "errou"); return; }
    if (mo->tipo == M_FANTASMA && sorteia(1, 100) <= 30) { msg("O fantasma se esquivou"); efeito(mo->x, mo->y, "#cfd8dc", "esquivou"); return; }
    int dano = sorteia(dano_min(), dano_max()) - dm->def, crit = sorteia(1, 100) <= J.critico;
    if (crit) dano = dano * 2 + 1;
    if (dano < 1) dano = 1;
    fere_monstro(m, dano, crit ? "#ff9800" : "#ffeb3b");
    if (mo->hp > 0) { msg(crit ? "Crítico! Você acertou %s (%d)" : "Você acertou %s (%d)", nome_m(mo->tipo, 0), dano); return; }
    mata(m);
}
static void heroi_sofre(int dano, const char *causa) {
    J.hp -= dano; efeito(J.hx, J.hy, "#ff5252", "-%d", dano);
    if (J.hp <= 0) { J.hp = 0; fim_de_jogo(0, causa); }
}
static void monstro_ataca(Monstro *mo, int distancia) {
    const DefMon *dm = &MON[mo->tipo]; int D = defesa();
    int ac = dm->acerto - 4 * D; ac = MAX(20, MIN(95, ac));
    if (sorteia(1, 100) > ac) { msg(distancia ? "%s lançou uma faísca e errou" : "%s errou você", nome_m(mo->tipo, 1)); return; }
    int dano = distancia ? sorteia(2, 6) + (J.andar - 1) / 2 - D / 2 : sorteia(dm->dmin, dm->dmax) + (J.andar - 1) / 2 - D / 2;
    if (dano < 1) dano = 1;
    char c[64]; snprintf(c, sizeof c, "Derrotado por %s", um_m(mo->tipo));
    if (distancia) msg("%s lançou uma faísca em você (%d)", nome_m(mo->tipo, 1), dano);
    else msg("%s %s você (%d)", nome_m(mo->tipo, 1), dm->verbo, dano);
    if (mo->tipo == M_ARANHA && sorteia(1, 100) <= 35) { if (!J.veneno) msg("Você foi envenenado!"); J.veneno = MAX(J.veneno, 4); }
    heroi_sofre(dano, c);
}
static void monstro_age(Monstro *mo) {
    if (J.estado) return;
    int dx = J.hx - mo->x, dy = J.hy - mo->y;
    if (abs(dx) <= 1 && abs(dy) <= 1 && pode_passo(mo->x, mo->y, dx, dy)) { monstro_ataca(mo, 0); return; }
    if (mo->tipo == M_BRUXO && vis[mo->y][mo->x] && MAX(abs(dx), abs(dy)) <= 4 && sorteia(0, 1) && linha_livre(mo->x, mo->y, J.hx, J.hy)) {
        monstro_ataca(mo, 1); return;
    }
    if (!vis[mo->y][mo->x]) mo->acordado--;   /* perdeu o herói de vista: desiste depois de um tempo */
    int melhor = -1, md = dist[mo->y][mo->x] < 0 ? 9999 : dist[mo->y][mo->x], k0 = sorteia(0, 7);
    int erratico = mo->tipo == M_MORCEGO && sorteia(1, 100) <= 40;
    for (int j = 0; j < 8; j++) {
        int k = (k0 + j) & 7, nx = mo->x + DX8[k], ny = mo->y + DY8[k];
        if (!pode_passo(mo->x, mo->y, DX8[k], DY8[k]) || monstro_em(nx, ny) >= 0 || (nx == J.hx && ny == J.hy) || bau_em(nx, ny) >= 0 || mercador_em(nx, ny)) continue;
        if (erratico) { melhor = k; break; }
        if (dist[ny][nx] >= 0 && dist[ny][nx] < md) { md = dist[ny][nx]; melhor = k; }
    }
    if (melhor >= 0) { mo->x += DX8[melhor]; mo->y += DY8[melhor]; }
}
static void monstros_agem(void) {
    bfs(J.hx, J.hy, 0, 0, -1, -1);   /* mapa de distâncias até o herói (um BFS por turno para todos) */
    for (int i = 0; i < J.nmon && !J.estado; i++) {
        Monstro *mo = &J.mon[i];
        if (vis[mo->y][mo->x] && abs(mo->x - J.hx) <= 7 && abs(mo->y - J.hy) <= 7) mo->acordado = 12;
        if (mo->acordado <= 0) continue;
        if (mo->tipo == M_GOSMA && (J.turno & 1)) continue;
        monstro_age(mo);
        if (mo->tipo == M_GOBLIN && J.turno % 2) monstro_age(mo);   /* rápido */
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
    J.turno++; pan_x = pan_y = 0;   /* a câmera volta ao herói */
    if (J.saciedade > 0) {
        J.saciedade--;
        if (J.saciedade == 150) msg("Você está com fome.");
        if (J.saciedade == 0) msg("Você está faminto! Coma algo.");
        int ritmo = J.equip[3] == I_ANEL_VIDA ? 3 : J.nivel >= 4 ? 5 : 7;
        if (J.hp < J.hpmax && !J.veneno && J.turno % ritmo == 0) J.hp++;
    } else if (J.turno % 10 == 0) {
        efeito(J.hx, J.hy, "#ff9800", "fome"); heroi_sofre(1, "Morreu de fome"); if (J.estado) return;
    }
    if (J.veneno > 0) {
        J.veneno--; heroi_sofre(1, "Morreu envenenado"); if (J.estado) return;
        if (!J.veneno) msg("O veneno passou.");
    }
    fov();
    monstros_agem();
    if (J.turno % 90 == 0) aparece_monstro();
}
static int guarda(int t) {   /* põe na mochila (empilha consumíveis); 0 se cheia */
    if (ITEM[t].classe == C_CONSUMO || ITEM[t].classe == C_PERGAMINHO)
        for (int k = 0; k < J.nmoch; k++) if (J.mochila[k] == t && J.qtd[k] < 99) { J.qtd[k]++; return 1; }
    if (J.nmoch >= MOCH) return 0;
    J.mochila[J.nmoch] = t; J.qtd[J.nmoch++] = 1; return 1;
}
static int pega(void) {   /* pega o que está sob o herói; 1 se pegou */
    int i = item_em(J.hx, J.hy); if (i < 0) return 0;
    int t = J.it[i].tipo;
    if (t == I_BAU) return 0;
    if (t == I_AMULETO) { J.it[i] = J.it[--J.nit]; msg("Você pegou o Amuleto da Brisa!"); fim_de_jogo(1, "Saiu com o Amuleto da Brisa"); return 1; }
    if (t == I_OURO) { int n = J.it[i].n; J.ouro += n; J.ouro_total += n; J.it[i] = J.it[--J.nit]; msg("Você pegou %d moedas de ouro", n); efeito(J.hx, J.hy, "#ffd54a", "+%d", n); return 1; }
    if (!guarda(t)) { msg("Mochila cheia: use ou largue algo"); return 0; }
    J.it[i] = J.it[--J.nit];
    msg("Você pegou %s", nome_i(t)); return 1;
}
static void abre_bau(int i) {
    int x = J.it[i].x, y = J.it[i].y, mimico = J.it[i].n == 1;
    J.it[i] = J.it[--J.nit];
    if (mimico) { poe_monstro(M_MIMICO, x, y); J.mon[J.nmon - 1].acordado = 12; msg("O baú era um mímico!"); return; }
    int n = sorteia(5, 12) * J.andar, t = sorteia(1, 100) <= 55 ? sorteia_equip(J.andar - 1, J.andar + 1) : sorteia_item();
    J.ouro += n; J.ouro_total += n; efeito(x, y, "#ffd54a", "+%d", n);
    if (guarda(t)) msg("No baú: %d moedas e %s", n, um_i(t));
    else { poe_item(t, x, y, 0); msg("No baú: %d moedas e %s (mochila cheia: ficou no chão)", n, um_i(t)); }
}
static void desce(void) {
    if (J.mapa[J.hy][J.hx] != ESCADA) return;
    J.andar++; andando = 0;
    gera_andar(); fov();
    if (J.andar > rec_andar) { rec_andar = J.andar; grava_recorde(); }
    if (J.andar == ANDARES) msg("Último andar! O Amuleto da Brisa está aqui.");
    else msg("Você desceu ao andar %d", J.andar);
    if (J.mx >= 0) msg("Um mercador está aqui! Toque nele para comprar e vender.");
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
static void abre_loja(void) { tela = T_LOJA; aba = 0; sel = -1; andando = 0; inicio_acao(); msg("Mercador: \"Bem-vindo! Dê uma olhada.\""); }
/* um passo da caminhada (chamado na hora do toque e depois a cada PASSO_S) */
static void passo_auto(void) {
    if (!andando || J.estado) { andando = 0; return; }
    if (J.hx == alvo_x && J.hy == alvo_y) { andando = 0; return; }
    int nx, ny;
    if (!proximo_passo(alvo_x, alvo_y, &nx, &ny)) { andando = 0; msg("Não há caminho até lá"); return; }
    inicio_acao();
    if (mercador_em(nx, ny)) {
        if (nx == alvo_x && ny == alvo_y) { andando = 0; abre_loja(); return; }
        J.mx = J.hx; J.my = J.hy; msg("O mercador dá passagem");   /* estava no caminho (ex.: numa porta): trocam de lugar */
    }
    int b = bau_em(nx, ny);
    if (b >= 0) { andando = 0; abre_bau(b); fim_de_turno(); return; }
    int m = monstro_em(nx, ny);
    if (m >= 0) { andando = 0; heroi_ataca(m); fim_de_turno(); return; }
    J.hx = nx; J.hy = ny;
    pega();
    fim_de_turno();
    if (J.estado) { andando = 0; return; }
    uint64_t v = monstros_visiveis();
    if (v & ~vistos_antes) { int k = __builtin_ctzll(v & ~vistos_antes); msg("Você vê %s!", um_m(J.mon[k].tipo)); andando = 0; }
    vistos_antes = v;
    if (J.hp < hp_antes || J.escolhas) andando = 0;   /* apanhou ou subiu de nível: para e deixa o jogador decidir */
    hp_antes = J.hp;
    if (J.hx == alvo_x && J.hy == alvo_y) { andando = 0; if (alvo_escada) desce(); }
}
static int vizinho(int x, int y) { return abs(x - J.hx) <= 1 && abs(y - J.hy) <= 1 && pode_passo(J.hx, J.hy, x - J.hx, y - J.hy); }
static void tocou_casa(int cx, int cy) {
    if (J.estado || J.escolhas || cx < 0 || cy < 0 || cx >= MW || cy >= MH) return;
    if (cx == J.hx && cy == J.hy) {   /* no próprio herói: pega, desce ou abre a ficha */
        inicio_acao();
        if (item_em(cx, cy) >= 0 && pega()) return;
        if (J.mapa[cy][cx] == ESCADA) { desce(); return; }
        tela = T_FICHA; return;
    }
    if (!J.visto[cy][cx]) { inicio_acao(); msg("Ainda não explorado"); return; }
    if (J.mapa[cy][cx] == PAREDE) return;
    if (vizinho(cx, cy)) {
        if (mercador_em(cx, cy)) { abre_loja(); return; }
        int b = bau_em(cx, cy); if (b >= 0) { inicio_acao(); abre_bau(b); fim_de_turno(); return; }
        int m = monstro_em(cx, cy); if (m >= 0 && vis[cy][cx]) { inicio_acao(); heroi_ataca(m); fim_de_turno(); return; }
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
static void le_pergaminho(int t) {
    if (t == I_P_MAPA) {
        for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) {
            if (J.mapa[y][x] != PAREDE) { J.visto[y][x] = 1; continue; }
            for (int k = 0; k < 8; k++) { int nx = x + DX8[k], ny = y + DY8[k]; if (passavel(nx, ny)) { J.visto[y][x] = 1; break; } }
        }
        msg("O mapa do andar se revela!");
    } else if (t == I_P_TELE) {
        for (int k = 0; k < 200; k++) { int x = sorteia(1, MW - 2), y = sorteia(1, MH - 2);
            if (casa_livre(x, y) && (abs(x - J.hx) > 6 || abs(y - J.hy) > 6)) { J.hx = x; J.hy = y; break; } }
        fov(); msg("Você foi teleportado!");
    } else {   /* fogo em todos os monstros à vista */
        int n = 0, dano = 6 + J.andar * 2;
        for (int i = J.nmon - 1; i >= 0; i--) if (vis[J.mon[i].y][J.mon[i].x]) { n++; fere_monstro(i, dano, "#ff7043"); if (J.mon[i].hp <= 0) mata(i); }
        msg(n ? "Chamas atingem %d inimigo(s)!" : "As chamas não acharam ninguém", n);
    }
}
static void usa(int s) {
    if (s < 0 || s >= J.nmoch || J.estado) return;
    inicio_acao();
    int t = J.mochila[s];
    if (modo_largar) {   /* larga no chão (na casa do herói ou ao lado) */
        int x = J.hx, y = J.hy;
        if (item_em(x, y) >= 0) { x = -1; for (int k = 0; k < 8; k++) if (casa_livre(J.hx + DX8[k], J.hy + DY8[k])) { x = J.hx + DX8[k]; y = J.hy + DY8[k]; break; } }
        if (x < 0 || J.nit >= MAXI) { msg("Não há lugar para largar aqui"); return; }
        poe_item(t, x, y, 0); tira_da_mochila(s); msg("Você largou %s", nome_i(t)); return;
    }
    switch (ITEM[t].classe) {
    case C_CONSUMO:
        if (t == I_CURA) {
            if (J.hp >= J.hpmax && !J.veneno) { msg("Sua vida já está cheia"); return; }
            int c = MAX(8, J.hpmax / 2); c = MIN(c, J.hpmax - J.hp); J.hp += c; J.veneno = 0;
            msg("Você bebeu a poção: +%d de vida", c); efeito(J.hx, J.hy, "#69f0ae", "+%d", c);
        } else if (t == I_VIGOR) {
            J.hpmax += 4; J.hp = J.hpmax; J.veneno = 0; msg("Você se sente mais forte! Vida máxima %d", J.hpmax); efeito(J.hx, J.hy, "#69f0ae", "+4");
        } else if (t == I_PAO) {
            if (J.saciedade > 850) { msg("Você está sem fome agora"); return; }
            J.saciedade = MIN(1000, J.saciedade + 600); msg("Você comeu o pão. Que delícia!");
        }
        tira_da_mochila(s); break;
    case C_PERGAMINHO: tira_da_mochila(s); le_pergaminho(t); break;
    case C_ARMA: case C_ESCUDO: case C_ARMADURA: case C_ANEL: {
        int sl = slot_de(t), velho = J.equip[sl]; J.equip[sl] = t;
        if (velho) J.mochila[s] = velho; else tira_da_mochila(s);
        if (sl == 0) msg("Você empunhou %s (dano %d-%d)", nome_i(t), dano_min(), dano_max());
        else if (sl == 3) msg("Você pôs %s", nome_i(t));
        else msg("Você vestiu %s (defesa %d)", nome_i(t), defesa());
        break; }
    default: return;
    }
    tela = T_JOGO;
    fim_de_turno();
}
static void desequipa(int sl) {   /* toque no cartão do equipamento: volta para a mochila */
    int t = J.equip[sl]; inicio_acao();
    if (!t) return;
    if (J.nmoch >= MOCH) { msg("Mochila cheia"); return; }
    J.equip[sl] = 0; guarda(t); msg("Você guardou %s", nome_i(t));
}
static void compra_ou_vende(void) {   /* botão de confirmar da loja */
    inicio_acao();
    if (aba == 0) {
        if (sel < 0 || sel >= NEST || !J.estoque[sel]) return;
        int t = J.estoque[sel], p = ITEM[t].valor;
        if (J.ouro < p) { msg("Ouro insuficiente: faltam %d", p - J.ouro); return; }
        if (!guarda(t)) { msg("Mochila cheia: venda algo antes"); return; }
        J.ouro -= p; J.estoque[sel] = 0; sel = -1; msg("Você comprou %s por %d", nome_i(t), p);
    } else {
        if (sel < 0 || sel >= J.nmoch) return;
        int t = J.mochila[sel], p = preco_venda(t);
        tira_da_mochila(sel); J.ouro += p; msg("Você vendeu %s por %d", nome_i(t), p);
        if (sel >= J.nmoch) sel = -1;
    }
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
    est_cor(cr, cores[id % 8], 1); cairo_new_path(cr); cairo_arc(cr, x + tam / 2, y + tam / 2, tam * 0.36, 0, 2 * M_PI); cairo_fill(cr);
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
    cairo_new_path(cr); cairo_arc(cr, cx, y + s * 0.32, s * 0.24, M_PI * 1.05, M_PI * 1.95); cairo_stroke(cr);
    cairo_arc(cr, cx, cy, s * 0.22, 0, 2 * M_PI); cairo_fill(cr);
    est_cor(cr, "#29b6f6", 1); cairo_arc(cr, cx, cy, s * 0.13, 0, 2 * M_PI); cairo_fill(cr);
    est_cor(cr, "#ffffff", 0.7); cairo_arc(cr, cx - s * 0.05, cy - s * 0.05, s * 0.04, 0, 2 * M_PI); cairo_fill(cr);
}
static void contorno(double lw) { est_cor(cr, "#2a1b1b", 1); cairo_set_line_width(cr, lw); cairo_stroke_preserve(cr); }
static void desenha_moedas(double x, double y, double s) {
    for (int k = 0; k < 3; k++) {
        double cx = x + s * (0.36 + 0.14 * (k % 2)), cy = y + s * (0.68 - 0.14 * k);
        cairo_new_path(cr); cairo_save(cr); cairo_translate(cr, cx, cy); cairo_scale(cr, 1, 0.55); cairo_arc(cr, 0, 0, s * 0.2, 0, 2 * M_PI); cairo_restore(cr);
        contorno(s * 0.05); est_cor(cr, k == 2 ? "#ffe082" : "#ffc107", 1); cairo_fill(cr);
    }
}
static void desenha_pergaminho(double x, double y, double s, const char *cor) {
    cairo_rectangle(cr, x + s * 0.24, y + s * 0.22, s * 0.52, s * 0.56); contorno(s * 0.05); est_cor(cr, "#f3e2b8", 1); cairo_fill(cr);
    for (int k = 0; k < 2; k++) { est_ret(cr, x + s * 0.18, y + s * (k ? 0.7 : 0.16), s * 0.64, s * 0.14, s * 0.07); contorno(s * 0.04); est_cor(cr, "#d7b98a", 1); cairo_fill(cr); }
    est_cor(cr, "#a1887f", 1); for (int k = 0; k < 3; k++) { cairo_rectangle(cr, x + s * 0.32, y + s * (0.36 + k * 0.09), s * 0.36, s * 0.035); cairo_fill(cr); }
    cairo_arc(cr, x + s * 0.62, y + s * 0.62, s * 0.09, 0, 2 * M_PI); est_cor(cr, cor, 1); cairo_fill(cr);
}
static void desenha_anel(double x, double y, double s, const char *cor) {
    cairo_new_path(cr); cairo_arc(cr, x + s / 2, y + s * 0.58, s * 0.22, 0, 2 * M_PI);
    est_cor(cr, "#2a1b1b", 1); cairo_set_line_width(cr, s * 0.16); cairo_stroke_preserve(cr);
    est_cor(cr, "#ffc107", 1); cairo_set_line_width(cr, s * 0.08); cairo_stroke(cr);
    cairo_arc(cr, x + s / 2, y + s * 0.32, s * 0.12, 0, 2 * M_PI); contorno(s * 0.04); est_cor(cr, cor, 1); cairo_fill(cr);
}
static void desenha_armadura(double x, double y, double s, const char *cor) {
    cairo_move_to(cr, x + s * 0.3, y + s * 0.2); cairo_line_to(cr, x + s * 0.42, y + s * 0.26); cairo_line_to(cr, x + s * 0.58, y + s * 0.26);
    cairo_line_to(cr, x + s * 0.7, y + s * 0.2); cairo_line_to(cr, x + s * 0.86, y + s * 0.34); cairo_line_to(cr, x + s * 0.76, y + s * 0.46);
    cairo_line_to(cr, x + s * 0.7, y + s * 0.42); cairo_line_to(cr, x + s * 0.7, y + s * 0.8); cairo_line_to(cr, x + s * 0.3, y + s * 0.8);
    cairo_line_to(cr, x + s * 0.3, y + s * 0.42); cairo_line_to(cr, x + s * 0.24, y + s * 0.46); cairo_line_to(cr, x + s * 0.14, y + s * 0.34);
    cairo_close_path(cr); contorno(s * 0.05); est_cor(cr, cor, 1); cairo_fill(cr);
    est_cor(cr, "#ffffff", 0.3); cairo_rectangle(cr, x + s * 0.46, y + s * 0.3, s * 0.08, s * 0.46); cairo_fill(cr);
}
static void desenha_item(int t, double x, double y, double s) {
    switch (ITEM[t].tile) {
    case D_AMULETO: desenha_amuleto(x, y, s); break;
    case D_PERG: desenha_pergaminho(x, y, s, ITEM[t].cor); break;
    case D_ANEL: desenha_anel(x, y, s, ITEM[t].cor); break;
    case D_ARMADURA: desenha_armadura(x, y, s, ITEM[t].cor); break;
    case D_OURO: desenha_moedas(x, y, s); break;
    default: if (s == CEL) tile(ITEM[t].tile, (int)x, (int)y); else tile_tam(ITEM[t].tile, x, y, s);
    }
}
static void camera(void) {   /* centrada no herói, deslocada pelo arrasto (pan), sem sair do mapa */
    int vh = H - MSGH, bx = J.hx * CEL + CEL / 2 - MAPW / 2, by = J.hy * CEL + CEL / 2 - vh / 2;
    cam_x = MAX(0, MIN(bx + pan_x, MW * CEL - MAPW)); cam_y = MAX(0, MIN(by + pan_y, MH * CEL - vh));
    pan_x = cam_x - MAX(0, MIN(bx, MW * CEL - MAPW)); pan_y = cam_y - MAX(0, MIN(by, MH * CEL - vh));   /* o arrasto não "acumula" além da borda */
}
enum { Z_FECHAR = 1, Z_MOCHILA, Z_ESPERAR, Z_MENU, Z_FICHA, Z_DIARIO, Z_CENTRO,
       Z_SLOT = 100, Z_EQUIP = 116, Z_MOCH_FECHAR = 120, Z_LARGAR,
       Z_CONTINUAR = 130, Z_NOVO, Z_AJUDA, Z_SAIR, Z_MENU_DIARIO, Z_VOLTAR = 140, Z_OK, Z_DENOVO = 150, Z_FIM_SAIR,
       Z_OPCAO = 160, Z_ABA = 170, Z_CONFIRMA = 172, Z_LOJA_FECHAR, Z_CARTAO = 180, Z_FICHA_FECHAR = 200, Z_DIARIO_FECHAR };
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
    if (J.mx >= 0 && J.visto[J.my][J.mx]) {   /* mercador, com um saquinho de moedas */
        int px = J.mx * CEL - cam_x, py = J.my * CEL - cam_y; tile(T_MERCADOR, px, py); desenha_moedas(px + 26, py + 22, 24);
    }
    for (int i = 0; i < J.nmon; i++) {   /* monstros: só os visíveis agora */
        Monstro *m = &J.mon[i]; if (!vis[m->y][m->x]) continue;
        int px = m->x * CEL - cam_x, py = m->y * CEL - cam_y, hpm = hp_mon(m->tipo);
        tile(MON[m->tipo].tile, px, py);
        if (m->hp < hpm) {
            est_cor(cr, "#000000", 0.6); cairo_rectangle(cr, px + 6, py + 1, CEL - 12, 6); cairo_fill(cr);
            est_cor(cr, "#ef5350", 1); cairo_rectangle(cr, px + 7, py + 2, (CEL - 14) * MAX(0, m->hp) / (double)hpm, 4); cairo_fill(cr);
        }
    }
    tile(T_HEROI, J.hx * CEL - cam_x, J.hy * CEL - cam_y);
    if (J.veneno) { est_cor(cr, "#7cb342", 0.35); cairo_rectangle(cr, J.hx * CEL - cam_x, J.hy * CEL - cam_y, CEL, CEL); cairo_fill(cr); }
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
    for (int i = 0; i < nefe; i++) {   /* números do turno (dano, cura, ouro) */
        double ex = efe[i].x * CEL - cam_x + CEL / 2.0, ey = efe[i].y * CEL - cam_y + 18;
        cairo_select_font_face(cr, "DejaVu Sans", 0, CAIRO_FONT_WEIGHT_BOLD); cairo_set_font_size(cr, 17 * EST_FONTE);
        cairo_text_extents_t te; cairo_text_extents(cr, efe[i].t, &te);
        cairo_move_to(cr, ex - te.x_advance / 2, ey); cairo_text_path(cr, efe[i].t);
        est_cor(cr, "#000000", 0.85); cairo_set_line_width(cr, 3.5); cairo_stroke_preserve(cr);
        est_cor(cr, efe[i].cor, 1); cairo_fill(cr);
    }
    if (pan_x || pan_y) {   /* o mapa foi arrastado: atalho para voltar ao herói */
        est_pilula(cr, 10, 10, 170, 44, "Voltar ao herói", "#2d6cdf", 0, 15); zona(10, 4, 170, 56, Z_CENTRO);
    }
    /* mensagens: as 2 últimas (as desta ação em branco); tocar abre o diário */
    est_cor(cr, "#000000", 0.62); cairo_rectangle(cr, 0, H - MSGH, MAPW, MSGH); cairo_fill(cr);
    int n = MIN(2, J.nmsg);
    for (int k = 0; k < n; k++) {
        int i = J.nmsg - n + k; int nova = J.msg_acao[i] == J.acao;
        est_cor(cr, nova ? "#ffffff" : "#9fb3c8", 1);
        est_texto(cr, J.msg[i], 12, H - MSGH + 24 + k * 26, 16, nova, 0, MAPW - 60);
    }
    est_glifo(cr, "documento", MAPW - 24, H - MSGH / 2, 22, "#9fb3c8", 1);
    zona(0, H - MSGH + 6, MAPW, MSGH - 6, Z_DIARIO);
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
static void barra_progresso(double x, double y, double w, double h, double fr, const char *cor) {
    est_cor(cr, T.texto2, 0.25); est_ret(cr, x, y, w, h, h / 2); cairo_fill(cr);
    if (fr > 0) { est_cor(cr, cor, 1); est_ret(cr, x, y, MAX(h, w * MIN(1, fr)), h, h / 2); cairo_fill(cr); }
}
static void desenha_barra(void) {
    double x = MAPW, bw = BARRA - 24;
    est_cor(cr, T.lateral, 1); cairo_rectangle(cr, x, 0, BARRA, H); cairo_fill(cr);
    est_cor(cr, T.texto2, 0.35); cairo_rectangle(cr, x, 0, 1, H); cairo_fill(cr);
    zona(x, 0, BARRA - 66, 150, Z_FICHA);   /* andar, vida, nível: abre a ficha */
    zona(x, 58, BARRA, 92, Z_FICHA);
    /* ✕ (salva e sai) */
    est_cor(cr, T.perigo, 1); est_ret(cr, W - 60, 8, 52, 40, 10); cairo_fill(cr);
    est_cor(cr, "#ffffff", 1); cairo_set_line_width(cr, 3); cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, W - 42, 20); cairo_line_to(cr, W - 26, 36); cairo_move_to(cr, W - 26, 20); cairo_line_to(cr, W - 42, 36); cairo_stroke(cr);
    zona(W - 66, 0, 66, 56, Z_FECHAR);
    char b[48];
    est_cor(cr, T.texto2, 1); est_texto(cr, "Andar", x + 12, 22, 12, 1, 0, 0);
    snprintf(b, sizeof b, "%d/%d", J.andar, ANDARES); est_cor(cr, T.texto, 1); est_texto(cr, b, x + 12, 46, 21, 1, 0, 70);
    /* vida */
    double fr = J.hpmax ? (double)J.hp / J.hpmax : 0;
    est_cor(cr, T.texto2, 1); est_texto(cr, "Vida", x + 12, 72, 12, 1, 0, 0);
    snprintf(b, sizeof b, "%d/%d", J.hp, J.hpmax); est_cor(cr, T.texto, 1); est_texto(cr, b, x + BARRA - 12, 72, 15, 1, 2, 80);
    barra_progresso(x + 12, 79, bw, 14, fr, J.veneno ? "#7cb342" : fr > 0.5 ? "#43a047" : fr > 0.25 ? "#fb8c00" : "#e53935");
    /* nível + XP, ouro */
    snprintf(b, sizeof b, "Nível %d", J.nivel); est_cor(cr, T.texto, 1); est_texto(cr, b, x + 12, 114, 14, 1, 0, 70);
    snprintf(b, sizeof b, "%d", J.ouro); est_cor(cr, T.texto, 1); double lw = est_texto(cr, b, x + BARRA - 12, 114, 14, 1, 2, 60);
    desenha_moedas(x + BARRA - 12 - lw - 26, 94, 20);
    barra_progresso(x + 12, 121, bw, 6, (double)J.xp / xp_prox(), "#ffd54a");
    const char *st = J.veneno ? "Envenenado" : J.saciedade == 0 ? "Faminto!" : J.saciedade <= 150 ? "Com fome" : J.escolhas ? "Escolha a melhoria" : NULL;
    if (st) { est_cor(cr, J.veneno ? "#7cb342" : J.escolhas ? T.destaque : J.saciedade ? "#fb8c00" : "#e53935", 1); est_texto(cr, st, x + 12, 146, 14, 1, 0, bw); }
    /* botões: dividem o resto da altura (≥ 64 px cada) */
    double y0 = 156, g = 10, h = (H - 8 - y0 - 2 * g) / 3; if (h < 64) h = 64;
    botao_lateral(x + 10, y0, BARRA - 20, h, "sacola", "Mochila", tela == T_MOCHILA, Z_MOCHILA);
    botao_lateral(x + 10, y0 + h + g, BARRA - 20, h, "ampulheta", "Esperar", 0, Z_ESPERAR);
    botao_lateral(x + 10, y0 + 2 * (h + g), BARRA - 20, h, "pontos", "Menu", tela == T_MENU || tela == T_AJUDA, Z_MENU);
}
static void painel(double *px, double *py, double w, double h) {   /* cartão escuro centrado no mapa */
    *px = (MAPW - w) / 2; *py = (H - h) / 2; if (*py < 8) *py = 8;
    est_cor(cr, "#000000", 0.5); cairo_rectangle(cr, 0, 0, MAPW, H); cairo_fill(cr);
    est_cor(cr, "#101820", 1); est_ret(cr, *px, *py, w, h, 16); cairo_fill(cr);
    est_cor(cr, "#ffffff", 0.12); cairo_set_line_width(cr, 1.5); est_ret(cr, *px + 0.75, *py + 0.75, w - 1.5, h - 1.5, 16); cairo_stroke(cr);
}
static void tela_cheia_fundo(const char *titulo) {   /* telas que ocupam toda a área do mapa (mochila, loja, ficha, diário) */
    est_cor(cr, "#101820", 1); cairo_rectangle(cr, 0, 0, MAPW, H); cairo_fill(cr);
    est_cor(cr, "#ffffff", 1); est_texto(cr, titulo, 16, 34, 20, 1, 0, 0);
}
static void ouro_texto(double x, double y, int n, double tam) {   /* "● 123" (moedas + número) */
    char b[16]; snprintf(b, sizeof b, "%d", n); desenha_moedas(x, y - tam * 1.15, tam * 1.5);
    est_cor(cr, "#ffd54a", 1); est_texto(cr, b, x + tam * 1.5 + 2, y, tam, 1, 0, 0);
}
static void linha_retorno(const char *dica) {   /* retorno da última ação (amarelo) ou a dica (cinza) */
    int m = J.nmsg - 1, nova = m >= 0 && J.msg_acao[m] == J.acao;
    est_cor(cr, nova ? "#ffd54a" : "#9fb3c8", 1); est_texto(cr, nova ? J.msg[m] : dica, 16, 74, 15, nova, 0, MAPW - 32);
}
static void desc_item(int t, char *b, size_t n) {
    switch (ITEM[t].classe) {
    case C_ARMA: snprintf(b, n, "Dano %d-%d%s", ITEM[t].a, ITEM[t].b, ITEM[t].b > (J.equip[0] ? ITEM[J.equip[0]].b : 2) ? "  ▲" : ""); break;
    case C_ESCUDO: case C_ARMADURA: { int sl = slot_de(t);
        snprintf(b, n, "Defesa %d%s", ITEM[t].a, (!J.equip[sl] || ITEM[t].a > ITEM[J.equip[sl]].a) ? "  ▲" : ""); break; }
    case C_ANEL: snprintf(b, n, "%s", t == I_ANEL_FORCA ? "Dano +2" : t == I_ANEL_PROT ? "Defesa +2" : "Cura mais rápido"); break;
    case C_PERGAMINHO: snprintf(b, n, "%s", t == I_P_MAPA ? "Mostra o andar" : t == I_P_TELE ? "Leva para longe" : "Queima os inimigos"); break;
    default: snprintf(b, n, "%s", t == I_CURA ? "Cura e tira veneno" : t == I_VIGOR ? "+4 vida máxima" : "Mata a fome");
    }
}
static void cartao_item(double cx, double cy, double cw, double ch, int t, int qtd, int destacado, const char *preco, int z) {
    char b[64];
    est_cor(cr, destacado ? T.destaque : "#ffffff", destacado ? 0.55 : 0.1); est_ret(cr, cx, cy, cw, ch, 12); cairo_fill(cr);
    if (destacado) { est_cor(cr, "#ffffff", 0.9); cairo_set_line_width(cr, 2.5); est_ret(cr, cx + 1.25, cy + 1.25, cw - 2.5, ch - 2.5, 12); cairo_stroke(cr); }
    int alto = preco && ch >= 110;   /* cartão grande da loja: ícone e preço em cima, nome e descrição embaixo */
    double ix = cx + 6, iy = alto ? cy + 10 : cy + (ch - CEL) / 2;
    desenha_item(t, ix, iy, CEL);
    if (qtd > 1) {   /* quantidade empilhada */
        char q[16]; snprintf(q, sizeof q, "×%d", qtd);
        est_cor(cr, T.destaque, 1); est_ret(cr, ix + 18, iy + 32, 30, 22, 11); cairo_fill(cr);
        est_cor(cr, "#ffffff", 1); est_texto(cr, q, ix + 33, iy + 48, 13, 1, 1, 28);
    }
    snprintf(b, sizeof b, "%s", ITEM[t].nome); maiuscula(b);
    double tx = alto ? cx + 12 : cx + 60, tw = alto ? cw - 24 : cw - 66, ny = alto ? cy + ch - 38 : cy + ch / 2 - 4;
    if (preco) {   /* preço em amarelo, com moedinhas */
        if (alto) { est_cor(cr, "#ffd54a", 1); double pw = est_texto(cr, preco, cx + cw - 12, cy + 42, 22, 1, 2, 0); desenha_moedas(cx + cw - 12 - pw - 30, cy + 18, 28); }
        else { est_cor(cr, "#ffd54a", 1); est_texto(cr, preco, cx + cw - 10, ny, 15, 1, 2, 50); tw -= 0; }
    }
    est_cor(cr, "#ffffff", 1); est_texto(cr, b, tx, ny, 15, 1, 0, preco && !alto ? tw - 46 : tw);
    desc_item(t, b, sizeof b);
    est_cor(cr, "#9fb3c8", 1); est_texto(cr, b, tx, ny + 22, 13, 0, 0, tw);
    zona(cx, cy, cw, ch, z);
}
static void desenha_mochila(void) {
    tela_cheia_fundo("Mochila"); ouro_texto(120, 34, J.ouro, 16);
    est_pilula(cr, MAPW - 262, 8, 118, 40, modo_largar ? "Largando" : "Largar", modo_largar ? T.perigo : "#8a6d3b", 0, 15);
    zona(MAPW - 268, 0, 124, 56, Z_LARGAR);
    est_pilula(cr, MAPW - 130, 8, 118, 40, "Fechar", "#5b7894", 0, 15); zona(MAPW - 136, 0, 136, 56, Z_MOCH_FECHAR);
    linha_retorno(modo_largar ? "Toque no item para largar no chão" : "Toque para usar · no equipado, para guardar");
    /* equipados: arma, escudo, armadura, anel (toque = guardar na mochila) */
    static const char *rot[4] = {"Arma", "Escudo", "Armadura", "Anel"};
    double ey = 86, ew = (MAPW - 24 - 3 * 8) / 4.0; char b[32];
    for (int k = 0; k < 4; k++) {
        int t = J.equip[k]; double ex = 12 + k * (ew + 8);
        est_cor(cr, "#ffffff", 0.07); est_ret(cr, ex, ey, ew, 58, 12); cairo_fill(cr);
        if (t) desenha_item(t, ex + 4, ey + 5, CEL);
        est_cor(cr, "#9fb3c8", 1); est_texto(cr, rot[k], ex + 56, ey + 24, 12, 0, 0, ew - 60);
        if (!t) snprintf(b, sizeof b, "%s", k ? "—" : "punhos");
        else if (k == 0) snprintf(b, sizeof b, "%d-%d", ITEM[t].a, ITEM[t].b);
        else if (k == 3) snprintf(b, sizeof b, "%s", t == I_ANEL_FORCA ? "força" : t == I_ANEL_PROT ? "proteção" : "vida");
        else snprintf(b, sizeof b, "def. %d", ITEM[t].a);
        est_cor(cr, "#ffffff", 1); est_texto(cr, b, ex + 56, ey + 46, 15, 1, 0, ew - 60);
        if (t) zona(ex, ey, ew, 58, Z_EQUIP + k);
    }
    /* 12 espaços: 3 colunas × 4 linhas */
    double gy = 152, cw = (MAPW - 12 - 3 * 10) / 3.0, ch = (H - gy - 8 - 3 * 6) / 4.0; if (ch < 64) ch = 64;
    for (int i = 0; i < MOCH; i++) {
        double cx = 12 + (i % 3) * (cw + 10), cy = gy + (i / 3) * (ch + 6);
        if (i >= J.nmoch) { est_cor(cr, "#ffffff", 0.04); est_ret(cr, cx, cy, cw, ch, 12); cairo_fill(cr); continue; }
        cartao_item(cx, cy, cw, ch, J.mochila[i], J.qtd[i], 0, NULL, Z_SLOT + i);
        if (modo_largar) { est_cor(cr, T.perigo, 0.8); cairo_set_line_width(cr, 2); est_ret(cr, cx + 1, cy + 1, cw - 2, ch - 2, 12); cairo_stroke(cr); }
    }
    if (!J.nmoch) { est_cor(cr, "#9fb3c8", 1); est_texto(cr, "A mochila está vazia", MAPW / 2.0, gy + 60, 16, 0, 1, 0); }
}
static void desenha_loja(void) {
    tela_cheia_fundo("Mercador"); ouro_texto(130, 34, J.ouro, 16);
    for (int k = 0; k < 2; k++) {   /* abas */
        double ax = MAPW - 392 + k * 128;
        est_pilula(cr, ax, 8, 120, 40, k ? "Vender" : "Comprar", aba == k ? T.destaque : "#9fb3c8", aba != k, 15); zona(ax - 2, 0, 124, 56, Z_ABA + k);
    }
    est_pilula(cr, MAPW - 130, 8, 118, 40, "Fechar", "#5b7894", 0, 15); zona(MAPW - 136, 0, 136, 56, Z_LOJA_FECHAR);
    linha_retorno(aba ? "Toque no item que quer vender" : "Toque no item que quer comprar");
    char b[80], p[16];
    double gy = 90, bar = 70, cw = (MAPW - 12 - 3 * 10) / 3.0;
    if (aba == 0) {   /* 6 itens à venda, cartões grandes */
        double ch = (H - gy - bar - 10) / 2.0;
        for (int i = 0; i < NEST; i++) {
            double cx = 12 + (i % 3) * (cw + 10), cy = gy + (i / 3) * (ch + 10);
            if (!J.estoque[i]) { est_cor(cr, "#ffffff", 0.04); est_ret(cr, cx, cy, cw, ch, 12); cairo_fill(cr);
                est_cor(cr, "#5b7894", 1); est_texto(cr, "Vendido", cx + cw / 2, cy + ch / 2 + 6, 15, 1, 1, 0); continue; }
            snprintf(p, sizeof p, "%d", ITEM[J.estoque[i]].valor);
            cartao_item(cx, cy, cw, ch, J.estoque[i], 1, sel == i, p, Z_CARTAO + i);
        }
    } else {   /* a mochila, com o preço de venda */
        double ch = (H - gy - bar - 3 * 6) / 4.0;
        for (int i = 0; i < MOCH; i++) {
            double cx = 12 + (i % 3) * (cw + 10), cy = gy + (i / 3) * (ch + 6);
            if (i >= J.nmoch) { est_cor(cr, "#ffffff", 0.04); est_ret(cr, cx, cy, cw, ch, 12); cairo_fill(cr); continue; }
            snprintf(p, sizeof p, "%d", preco_venda(J.mochila[i]));
            cartao_item(cx, cy, cw, ch, J.mochila[i], J.qtd[i], sel == i, p, Z_CARTAO + i);
        }
        if (!J.nmoch) { est_cor(cr, "#9fb3c8", 1); est_texto(cr, "Nada para vender", MAPW / 2.0, gy + 60, 16, 0, 1, 0); }
    }
    /* confirmar (botão grande embaixo: a faixa de baixo do touch é imprecisa) */
    double bw = MIN(440, MAPW - 40), bx = (MAPW - bw) / 2, by = H - bar + 6;
    int t = aba == 0 ? (sel >= 0 && sel < NEST ? J.estoque[sel] : 0) : (sel >= 0 && sel < J.nmoch ? J.mochila[sel] : 0);
    if (!t) { est_cor(cr, "#9fb3c8", 1); est_texto(cr, "Escolha um item acima", MAPW / 2.0, by + 34, 15, 0, 1, 0); return; }
    if (aba == 0) {
        int pode = J.ouro >= ITEM[t].valor;
        if (pode) snprintf(b, sizeof b, "Comprar %s por %d", ITEM[t].nome, ITEM[t].valor); else snprintf(b, sizeof b, "Faltam %d de ouro", ITEM[t].valor - J.ouro);
        est_pilula(cr, bx, by, bw, 54, b, pode ? T.ok : "#5b7894", 0, 17);
    } else { snprintf(b, sizeof b, "Vender %s por %d", ITEM[t].nome, preco_venda(t)); est_pilula(cr, bx, by, bw, 54, b, "#c9a227", 0, 17); }
    zona(bx, by - 4, bw, 62, Z_CONFIRMA);
}
static void desenha_nivel(void) {   /* "Subiu para o nível N!": escolha 1 de 3 melhorias */
    est_cor(cr, "#000000", 0.72); cairo_rectangle(cr, 0, 0, MAPW, H); cairo_fill(cr);
    char b[64]; snprintf(b, sizeof b, "Subiu para o nível %d!", J.nivel - J.escolhas + 1);
    est_cor(cr, "#ffd54a", 1); est_texto(cr, b, MAPW / 2.0, 70, 26, 1, 1, MAPW - 20);
    est_cor(cr, "#e6eef6", 1); est_texto(cr, "Escolha uma melhoria", MAPW / 2.0, 102, 16, 0, 1, 0);
    static const char *tit[NOPC] = {"", "Vida", "Força", "Defesa", "Precisão", "Crítico"};
    double cw = (MAPW - 24 - 2 * 12) / 3.0, ch = 240, cy = 130;
    for (int k = 0; k < 3; k++) {
        int o = J.opcoes[k]; double cx = 12 + k * (cw + 12), ic = cx + cw / 2;
        est_cartao(cr, cx, cy, cw, ch, 0);
        est_cor(cr, "#2d6cdf", 0.15); cairo_new_path(cr); cairo_arc(cr, ic, cy + 62, 42, 0, 2 * M_PI); cairo_fill(cr);
        switch (o) {
        case O_VIDA: tile_tam(115, ic - 32, cy + 30, 64); break;
        case O_FORCA: tile_tam(106, ic - 32, cy + 30, 64); break;
        case O_DEFESA: tile_tam(101, ic - 32, cy + 30, 64); break;
        case O_PRECISAO: for (int r = 3; r >= 1; r--) { est_cor(cr, r % 2 ? "#e53935" : "#ffffff", 1); cairo_arc(cr, ic, cy + 62, r * 10, 0, 2 * M_PI); cairo_fill(cr); } break;
        default: est_glifo(cr, "estrela", ic, cy + 62, 56, "#ffb300", 1);
        }
        est_cor(cr, T.texto, 1); est_texto(cr, tit[o], ic, cy + 140, 20, 1, 1, cw - 16);
        switch (o) {
        case O_VIDA: snprintf(b, sizeof b, "+8 (%d → %d)", J.hpmax, J.hpmax + 8); break;
        case O_FORCA: snprintf(b, sizeof b, "Dano +1 (%d-%d)", dano_min() + 1, dano_max() + 1); break;
        case O_DEFESA: snprintf(b, sizeof b, "+1 (%d → %d)", defesa(), defesa() + 1); break;
        case O_PRECISAO: snprintf(b, sizeof b, "+8%% (%d%% → %d%%)", MIN(97, J.precisao), MIN(97, J.precisao + 8)); break;
        default: snprintf(b, sizeof b, "+6%% (%d%% → %d%%)", J.critico, J.critico + 6);
        }
        est_cor(cr, T.texto2, 1); est_texto(cr, b, ic, cy + 172, 14, 0, 1, cw - 16);
        est_pilula(cr, cx + 16, cy + ch - 56, cw - 32, 44, "Escolher", T.ok, 0, 15);
        zona(cx, cy, cw, ch, Z_OPCAO + k);
    }
    if (J.escolhas > 1) { snprintf(b, sizeof b, "Mais %d melhoria(s) depois desta", J.escolhas - 1); est_cor(cr, "#9fb3c8", 1); est_texto(cr, b, MAPW / 2.0, H - 40, 14, 0, 1, 0); }
}
static void desenha_ficha(void) {
    tela_cheia_fundo("Ficha do herói");
    est_pilula(cr, MAPW - 130, 8, 118, 40, "Fechar", "#5b7894", 0, 15); zona(MAPW - 136, 0, 136, 56, Z_FICHA_FECHAR);
    char b[64];
    /* esquerda: herói, nível, XP */
    est_cor(cr, "#ffffff", 0.06); est_ret(cr, 12, 60, 200, H - 72, 14); cairo_fill(cr);
    tile_tam(T_HEROI, 112 - 48, 76, 96);
    snprintf(b, sizeof b, "Nível %d", J.nivel); est_cor(cr, "#ffffff", 1); est_texto(cr, b, 112, 204, 22, 1, 1, 180);
    barra_progresso(28, 218, 168, 12, (double)J.xp / xp_prox(), "#ffd54a");
    snprintf(b, sizeof b, "XP %d de %d", J.xp, xp_prox()); est_cor(cr, "#9fb3c8", 1); est_texto(cr, b, 112, 250, 13, 0, 1, 180);
    ouro_texto(40, 292, J.ouro, 18);
    snprintf(b, sizeof b, "Andar %d · %d monstros", J.andar, J.mortes); est_cor(cr, "#9fb3c8", 1); est_texto(cr, b, 112, 330, 13, 0, 1, 180);
    snprintf(b, sizeof b, "Turno %d", J.turno); est_texto(cr, b, 112, 352, 13, 0, 1, 180);
    if (J.veneno || J.saciedade <= 150) { est_cor(cr, J.veneno ? "#7cb342" : "#fb8c00", 1); est_texto(cr, J.veneno ? "Envenenado" : "Com fome", 112, 380, 15, 1, 1, 180); }
    /* direita: atributos e equipamento */
    double x = 228, w = MAPW - x - 12;
    const char *rot[5] = {"Vida", "Dano", "Defesa", "Precisão", "Crítico"}; char val[5][24];
    snprintf(val[0], 24, "%d/%d", J.hp, J.hpmax); snprintf(val[1], 24, "%d-%d", dano_min(), dano_max());
    snprintf(val[2], 24, "%d", defesa()); snprintf(val[3], 24, "%d%%", MIN(97, J.precisao)); snprintf(val[4], 24, "%d%%", J.critico);
    for (int k = 0; k < 5; k++) {
        double y = 60 + k * 38;
        est_cor(cr, "#ffffff", k % 2 ? 0.03 : 0.07); est_ret(cr, x, y, w, 34, 8); cairo_fill(cr);
        est_cor(cr, "#9fb3c8", 1); est_texto(cr, rot[k], x + 14, y + 23, 15, 0, 0, 0);
        est_cor(cr, "#ffffff", 1); est_texto(cr, val[k], x + w - 14, y + 23, 17, 1, 2, 0);
    }
    static const char *sl[4] = {"Arma", "Escudo", "Armadura", "Anel"};
    for (int k = 0; k < 4; k++) {
        double y = 262 + k * 52; int t = J.equip[k];
        est_cor(cr, "#ffffff", 0.06); est_ret(cr, x, y, w, 48, 10); cairo_fill(cr);
        if (t) desenha_item(t, x + 2, y, CEL);
        est_cor(cr, "#9fb3c8", 1); est_texto(cr, sl[k], x + 58, y + 20, 12, 0, 0, 0);
        if (t) { snprintf(b, sizeof b, "%s", ITEM[t].nome); maiuscula(b); } else snprintf(b, sizeof b, "%s", k ? "nada" : "punhos");
        est_cor(cr, "#ffffff", 1); est_texto(cr, b, x + 58, y + 40, 15, 1, 0, w - 66);
    }
}
static void desenha_diario(void) {
    tela_cheia_fundo("Diário");
    est_cor(cr, "#9fb3c8", 1); est_texto(cr, "arraste para rolar", 110, 33, 13, 0, 0, 0);
    est_pilula(cr, MAPW - 130, 8, 118, 40, "Fechar", "#5b7894", 0, 15); zona(MAPW - 136, 0, 136, 56, Z_DIARIO_FECHAR);
    double topo = 60, lh = 30; int cabe = (int)((H - topo - 8) / lh);
    int max_rol = MAX(0, (J.nmsg - cabe)) * (int)lh; rolagem = MAX(0, MIN(rolagem, max_rol));
    cairo_save(cr); cairo_rectangle(cr, 0, topo, MAPW, H - topo); cairo_clip(cr);
    for (int i = J.nmsg - 1, k = 0; i >= 0; i--, k++) {   /* mais nova embaixo */
        double y = H - 16 - k * lh + rolagem; if (y < topo || y > H + lh) continue;
        if (k % 2 == 0) { est_cor(cr, "#ffffff", 0.04); cairo_rectangle(cr, 8, y - 21, MAPW - 16, lh); cairo_fill(cr); }
        est_cor(cr, J.msg_acao[i] == J.acao ? "#ffffff" : "#c7d3df", 1); est_texto(cr, J.msg[i], 18, y, 15, 0, 0, MAPW - 36);
    }
    cairo_restore(cr);
    if (max_rol > 0) {   /* barra de rolagem */
        double ah = H - topo - 16, bh = MAX(30, ah * cabe / (double)J.nmsg), by = topo + 8 + (ah - bh) * (1 - rolagem / (double)max_rol);
        est_cor(cr, "#ffffff", 0.25); est_ret(cr, MAPW - 8, by, 4, bh, 2); cairo_fill(cr);
    }
}
static void botao_painel(double x, double y, double w, const char *rot, const char *cor, int z) {
    est_pilula(cr, x, y, w, 52, rot, cor, 0, 17); zona(x, y - 4, w, 60, z);
}
static void desenha_menu(void) {
    double x, y, w = 330, h = 396; painel(&x, &y, w, h);
    est_cor(cr, "#ffffff", 1); est_texto(cr, "Masmorra", x + w / 2, y + 40, 22, 1, 1, 0);
    char b[64]; snprintf(b, sizeof b, "Recorde: %d pontos (andar %d)", rec_pontos, MAX(1, rec_andar));
    est_cor(cr, "#9fb3c8", 1); est_texto(cr, b, x + w / 2, y + 68, 13, 0, 1, w - 30);
    double bx = x + 35, bw = w - 70;
    botao_painel(bx, y + 86, bw, "Continuar", T.ok, Z_CONTINUAR);
    botao_painel(bx, y + 146, bw, "Diário", "#5b7894", Z_MENU_DIARIO);
    botao_painel(bx, y + 206, bw, confirma_novo ? "Toque de novo: recomeçar" : "Novo jogo", confirma_novo ? T.perigo : "#5b7894", Z_NOVO);
    botao_painel(bx, y + 266, bw, "Como jogar", "#5b7894", Z_AJUDA);
    botao_painel(bx, y + 326, bw, "Salvar e sair", "#8a6d3b", Z_SAIR);
}
static void desenha_ajuda(void) {
    double x, y, w = MIN(620, MAPW - 16), h = H - 16; painel(&x, &y, w, h);
    est_cor(cr, "#ffffff", 1); est_texto(cr, "Como jogar", x + 24, y + 36, 20, 1, 0, 0);
    static const char *L[] = {
        "Toque no chão: o herói anda até lá.",
        "Toque num monstro, baú ou no mercador: vai até lá.",
        "Itens e ouro são pegos ao passar por cima.",
        "Toque na escada para descer.",
        "Toque no herói ou na vida: ficha do herói.",
        "Esperar: passa 1 turno. Segure: descansa.",
        "Arraste o dedo para olhar o mapa.",
        "Ao subir de nível, escolha uma melhoria.",
        "No 8º andar, pegue o Amuleto da Brisa!"};
    for (int i = 0; i < 9; i++) {
        est_cor(cr, T.destaque, 1); cairo_new_path(cr); cairo_arc(cr, x + 32, y + 68 + i * 33 - 6, 5, 0, 2 * M_PI); cairo_fill(cr);
        est_cor(cr, "#e6eef6", 1); est_texto(cr, L[i], x + 46, y + 68 + i * 33, 16, 0, 0, w - 64);
    }
    botao_painel(x + (w - 200) / 2, y + h - 64, 200, "Voltar", T.ok, Z_VOLTAR);
}
static void desenha_aviso(void) {
    double x, y, w = MIN(500, MAPW - 20), h = 210; painel(&x, &y, w, h);
    est_cor(cr, "#ffd54a", 1); est_texto(cr, "Aviso", x + w / 2, y + 44, 22, 1, 1, 0);
    char b[160]; snprintf(b, sizeof b, "%s", aviso); char *sep = strchr(b, '\n'); if (sep) *sep++ = 0;
    est_cor(cr, "#e6eef6", 1); est_texto(cr, b, x + w / 2, y + 84, 15, 0, 1, w - 30);
    if (sep) est_texto(cr, sep, x + w / 2, y + 110, 15, 0, 1, w - 30);
    botao_painel(x + (w - 180) / 2, y + h - 70, 180, "OK", T.ok, Z_OK);
}
static void desenha_fim(void) {
    double x, y, w = MIN(460, MAPW - 20), h = 380; painel(&x, &y, w, h);
    int venceu = J.estado == 2;
    if (venceu) desenha_amuleto(x + w / 2 - 40, y + 14, 80); else tile_tam(T_TUMULO, x + w / 2 - 40, y + 14, 80);
    est_cor(cr, venceu ? "#ffd54a" : "#ffffff", 1); est_texto(cr, venceu ? "Você venceu!" : "Fim de jogo", x + w / 2, y + 124, 24, 1, 1, w - 30);
    est_cor(cr, "#b8c6d4", 1); est_texto(cr, J.causa, x + w / 2, y + 152, 15, 0, 1, w - 30);
    char b[80];
    const char *rot[5] = {"Andar", "Nível", "Monstros", "Ouro", "Turnos"}; int val[5] = {J.andar, J.nivel, J.mortes, J.ouro_total, J.turno};
    for (int k = 0; k < 5; k++) {
        double cx = x + 16 + (w - 32) * (k + 0.5) / 5;
        est_cor(cr, "#9fb3c8", 1); est_texto(cr, rot[k], cx, y + 186, 12, 0, 1, 0);
        snprintf(b, sizeof b, "%d", val[k]); est_cor(cr, "#ffffff", 1); est_texto(cr, b, cx, y + 212, 19, 1, 1, (w - 32) / 5 - 4);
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
    else if (J.escolhas) desenha_nivel();
    else switch (tela) {
        case T_MOCHILA: desenha_mochila(); break;
        case T_MENU: desenha_menu(); break;
        case T_AJUDA: desenha_ajuda(); break;
        case T_LOJA: desenha_loja(); break;
        case T_FICHA: desenha_ficha(); break;
        case T_DIARIO: desenha_diario(); break;
        case T_AVISO: desenha_aviso(); break;
    }
    cairo_pop_group_to_source(cr); cairo_paint(cr); descarrega();
}

/* ---------- toque ---------- */
static void acao_zona(int z) {
    if (z != Z_NOVO) confirma_novo = 0;
    if (z == Z_FECHAR || z == Z_SAIR || z == Z_FIM_SAIR) { sair = 1; return; }
    if (J.estado) { if (z == Z_DENOVO) novo_jogo(rnd() ^ (uint32_t)time(NULL)); return; }
    if (J.escolhas) { if (z >= Z_OPCAO && z < Z_OPCAO + 3) { inicio_acao(); escolhe(z - Z_OPCAO); } return; }
    if (z >= Z_SLOT && z < Z_SLOT + MOCH && tela == T_MOCHILA) { usa(z - Z_SLOT); return; }
    if (z >= Z_EQUIP && z < Z_EQUIP + 4 && tela == T_MOCHILA) { desequipa(z - Z_EQUIP); return; }
    if (z >= Z_CARTAO && z < Z_CARTAO + MOCH && tela == T_LOJA) { sel = sel == z - Z_CARTAO ? -1 : z - Z_CARTAO; return; }
    switch (z) {
    case Z_MOCHILA: tela = tela == T_MOCHILA ? T_JOGO : T_MOCHILA; modo_largar = 0; andando = 0; inicio_acao(); break;
    case Z_ESPERAR: tela = T_JOGO; andando = 0; espera(1); break;
    case Z_MENU: tela = tela == T_MENU || tela == T_AJUDA ? T_JOGO : T_MENU; andando = 0; break;
    case Z_FICHA: tela = tela == T_FICHA ? T_JOGO : T_FICHA; andando = 0; break;
    case Z_DIARIO: case Z_MENU_DIARIO: tela = T_DIARIO; rolagem = 0; andando = 0; break;
    case Z_CENTRO: pan_x = pan_y = 0; break;
    case Z_LARGAR: modo_largar = !modo_largar; inicio_acao(); break;
    case Z_MOCH_FECHAR: case Z_CONTINUAR: case Z_LOJA_FECHAR: case Z_FICHA_FECHAR: case Z_DIARIO_FECHAR: case Z_OK: tela = T_JOGO; modo_largar = 0; break;
    case Z_VOLTAR: tela = T_MENU; break;
    case Z_NOVO: if (confirma_novo) novo_jogo(rnd() ^ (uint32_t)time(NULL)); else confirma_novo = 1; break;
    case Z_AJUDA: tela = T_AJUDA; break;
    case Z_ABA: case Z_ABA + 1: aba = z - Z_ABA; sel = -1; inicio_acao(); break;
    case Z_CONFIRMA: compra_ou_vende(); break;
    }
}
/* toque completo (apertou em (x,y) com a zona z e soltou perto) */
static void solta(int z, int x, int y) {
    if (z >= 0) { acao_zona(z); return; }
    if (tela || J.estado || J.escolhas || x >= MAPW || x < 0 || y < 0) return;
    tocou_casa((x + cam_x) / CEL, (y + cam_y) / CEL);
}
static void descansa(void) { tela = T_JOGO; andando = 0; espera(200); }
/* apertar / mover / soltar: o mesmo caminho para o X e para o teste. Arrasto > ARRASTO px rola o mapa (ou o diário). */
static int ap_ativo, ap_alvo = -1, ap_x, ap_y, arrastando, segurou, pan0x, pan0y, rol0; static double t_aperto;
static void toque_aperta(int x, int y) {
    andando = 0;   /* qualquer toque interrompe a caminhada */
    ap_ativo = 1; ap_x = x; ap_y = y; ap_alvo = zona_em(x, y); segurou = 0; arrastando = 0; t_aperto = agora();
    pan0x = pan_x; pan0y = pan_y; rol0 = rolagem;
    if (ap_alvo >= 0) { est_realca(cr, sup, x, y); return; }
    if (!tela && !J.estado && !J.escolhas && x < MAPW) { toque_cx = (x + cam_x) / CEL; toque_cy = (y + cam_y) / CEL; desenha(); }
}
static int toque_move(int x, int y) {   /* 1 = precisa redesenhar */
    if (!ap_ativo || segurou) return 0;
    int dx = x - ap_x, dy = y - ap_y;
    if (!arrastando) {
        if (dx * dx + dy * dy <= ARRASTO * ARRASTO) return 0;
        int pode = tela == T_DIARIO ? 1 : (!tela && !J.estado && !J.escolhas && ap_x < MAPW && (ap_alvo < 0 || ap_alvo == Z_DIARIO));
        if (!pode) return 0;
        arrastando = 1; toque_cx = -1;
    }
    if (tela == T_DIARIO) rolagem = rol0 + dy; else { pan_x = pan0x - dx; pan_y = pan0y - dy; }
    return 1;
}
static void toque_solta(int x, int y) {
    if (!ap_ativo) return;
    ap_ativo = 0; toque_cx = -1;
    if (segurou || arrastando) { segurou = arrastando = 0; ap_alvo = -1; return; }   /* já descansou / só rolou */
    int z = zona_em(x, y), mx = x - ap_x, my = y - ap_y;
    /* ação no soltar: mesma zona do apertar; no mapa, vale a casa do apertar (o dedo deriva ao soltar) */
    if (ap_alvo >= 0 ? z == ap_alvo : mx * mx + my * my < 48 * 48) solta(ap_alvo, ap_x, ap_y);
    ap_alvo = -1;
}

/* ---------- prévia PNG (no PC, sem X) ---------- */
static void poe_perto(int tipo, int dist_) {   /* põe um monstro numa casa livre perto do herói */
    for (int r = dist_; r <= 6; r++) for (int k = 0; k < 8; k++) {
        int x = J.hx + DX8[k] * r, y = J.hy + DY8[k] * r;
        if (x > 0 && y > 0 && x < MW && y < MH && casa_livre(x, y) && vis[y][x]) { poe_monstro(tipo, x, y); J.mon[J.nmon - 1].acordado = 12; return; }
    }
}
static void poe_item_perto(int tipo, int n, int r) {
    for (int k = 0; k < 8; k++) { int x = J.hx + DX8[k] * r, y = J.hy + DY8[k] * r; if (x > 0 && y > 0 && x < MW && y < MH && casa_livre(x, y)) { poe_item(tipo, x, y, n); return; } }
}
static void mochila_cheia_de_exemplo(void) {
    int add[] = {I_ESPADA, I_COURO, I_VIGOR, I_P_MAPA, I_P_FOGO, I_ANEL_FORCA, I_MACHADO}; J.nmoch = 2;
    for (int i = 0; i < 7; i++) { J.mochila[J.nmoch] = add[i]; J.qtd[J.nmoch++] = 1; }
    J.qtd[0] = 3; J.qtd[1] = 2; J.qtd[6] = 2; J.ouro = 137; J.equip[1] = I_ESC_MADEIRA;
}
static int previa(const char *png, const char *cena) {
    /* cenas: inicio andando combate mochila largar menu ajuda fim vitoria fome nivel ficha loja vender bau mercador
              arrasto diario aviso andar8 */
    tema_carrega(); W = 800; H = 480; MAPW = W - BARRA;
    sup = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H); cr = cairo_create(sup); carrega_folha(sup);
    rec_pontos = 1740; rec_andar = 6;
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
    } else if (!strcmp(cena, "mochila") || !strcmp(cena, "largar")) {
        mochila_cheia_de_exemplo(); tela = T_MOCHILA; inicio_acao(); modo_largar = !strcmp(cena, "largar");
    } else if (!strcmp(cena, "menu")) tela = T_MENU;
    else if (!strcmp(cena, "ajuda")) tela = T_AJUDA;
    else if (!strcmp(cena, "fim")) { J.andar = 4; J.nivel = 5; J.mortes = 22; J.turno = 912; J.ouro_total = 210; poe_perto(M_ARANHA, 1); fov(); fim_de_jogo(0, "Derrotado por uma aranha"); }
    else if (!strcmp(cena, "vitoria")) { J.andar = 8; J.nivel = 11; J.mortes = 96; J.turno = 4210; J.ouro_total = 1350; fim_de_jogo(1, "Saiu com o Amuleto da Brisa"); }
    else if (!strcmp(cena, "fome")) { J.saciedade = 120; J.hp = 6; msg("Você está com fome."); }
    else if (!strcmp(cena, "nivel")) { inicio_acao(); ganha_xp(xp_prox()); }
    else if (!strcmp(cena, "ficha")) { mochila_cheia_de_exemplo(); J.nivel = 4; J.xp = 19; J.forca = 1; J.def_base = 1; J.critico = 11; J.equip[0] = I_ESPADA; J.equip[2] = I_COURO; J.equip[3] = I_ANEL_VIDA; J.mortes = 17; J.turno = 640; J.andar = 3; tela = T_FICHA; }
    else if (!strcmp(cena, "loja") || !strcmp(cena, "vender") || !strcmp(cena, "mercador")) {
        J.andar = 4; gera_andar(); fov(); mochila_cheia_de_exemplo(); J.ouro = 95; inicio_acao();
        if (strcmp(cena, "mercador")) { abre_loja(); if (!strcmp(cena, "vender")) { aba = 1; sel = 2; } else sel = 3; }
        else msg("Um mercador está aqui! Toque nele para comprar e vender.");
    } else if (!strcmp(cena, "bau")) {
        if (casa_livre(J.hx + 1, J.hy)) poe_item(I_BAU, J.hx + 1, J.hy, 0); else poe_item_perto(I_BAU, 0, 1);
        poe_item_perto(I_OURO, 24, 2); poe_item_perto(I_P_TELE, 0, 3);
        fov(); inicio_acao(); msg("Um baú! Toque nele para abrir.");
    } else if (!strcmp(cena, "arrasto")) { pan_x = 260; pan_y = 120; }
    else if (!strcmp(cena, "diario")) { for (int i = 0; i < 30; i++) { inicio_acao(); msg(i % 3 ? "Você acertou o rato (%d)" : "O morcego mordeu você (%d)", i % 5 + 1); } tela = T_DIARIO; rolagem = 0; }
    else if (!strcmp(cena, "aviso")) { snprintf(aviso, sizeof aviso, "O jogo salvo é da versão 1 e não serve na 2.\nComeçamos uma aventura nova!"); tela = T_AVISO; }
    else if (!strcmp(cena, "andar8")) { J.andar = 8; gera_andar(); fov(); J.nivel = 10; J.hp = J.hpmax = 64; J.equip[0] = I_FLAMEJANTE; J.equip[2] = I_PLACAS; }
    desenha(); cairo_surface_write_to_png(sup, png);
    cairo_destroy(cr); cairo_surface_destroy(sup); if (folha48) cairo_surface_destroy(folha48); if (folha16) cairo_surface_destroy(folha16);
    return 0;
}

/* ---------- X ---------- */
static int erro_io(Display *dp) { (void)dp; if (!J.estado) salva(); _exit(0); return 0; }   /* o X caiu: salva antes de sair */
static void ao_terminar(int s) { (void)s; termina = 1; }
static void abre_jogo(void) {   /* continua o salvo; se for de outra versão, jogo novo com aviso */
    int r = carrega();
    if (r == 1) { fov(); inicio_acao(); msg("Bem-vindo de volta! Andar %d", J.andar); return; }
    novo_jogo((uint32_t)time(NULL) ^ ((uint32_t)getpid() << 16));
    if (r < 0) { snprintf(aviso, sizeof aviso, "O jogo salvo é da versão 1 e não serve na 2.\nComeçamos uma aventura nova!"); tela = T_AVISO; }
}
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
    XSelectInput(d, win, ExposureMask | ButtonPressMask | ButtonReleaseMask | Button1MotionMask | StructureNotifyMask | KeyPressMask);
    XMapRaised(d, win);
    sup = cairo_xlib_surface_create(d, win, DefaultVisual(d, scr), W, H); cr = cairo_create(sup);
    carrega_folha(sup);
    caminhos(); le_recorde(); abre_jogo();
    XSetIOErrorHandler(erro_io);
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = ao_terminar;
    sigaction(SIGTERM, &sa, NULL); sigaction(SIGHUP, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    double prox_passo = 0;
    while (!sair && !termina) {
        if (!XPending(d)) {
            double t = agora(), prazo = 0; int tem_prazo = 0;
            if (andando) { tem_prazo = 1; prazo = prox_passo; }
            else if (ap_ativo && ap_alvo == Z_ESPERAR && !segurou) { tem_prazo = 1; prazo = t_aperto + SEGURA_S; }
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
            if (k == XK_Escape) { if (tela) { tela = T_JOGO; desenha(); } else break; continue; }
            if (k == XK_Up || k == XK_KP_8) dy = -1; else if (k == XK_Down || k == XK_KP_2) dy = 1;
            else if (k == XK_Left || k == XK_KP_4) dx = -1; else if (k == XK_Right || k == XK_KP_6) dx = 1;
            else if (k == XK_KP_7) dx = dy = -1; else if (k == XK_KP_9) { dx = 1; dy = -1; } else if (k == XK_KP_1) { dx = -1; dy = 1; } else if (k == XK_KP_3) dx = dy = 1;
            else if (k == XK_space || k == XK_KP_5) { if (!tela && !J.escolhas) espera(1); desenha(); continue; }
            else if (k == XK_i) { acao_zona(Z_MOCHILA); desenha(); continue; }
            else continue;
            if (!tela && !J.estado) { andando = 0; tocou_casa(J.hx + dx, J.hy + dy); andando = 0; desenha(); }
        } else if (e.type == ButtonPress && e.xbutton.button == 1) {
            toque_aperta(e.xbutton.x, e.xbutton.y); descarrega();
        } else if (e.type == MotionNotify) {
            while (XCheckTypedWindowEvent(d, win, MotionNotify, &e)) ;   /* só a posição mais recente */
            if (toque_move(e.xmotion.x, e.xmotion.y)) desenha();
        } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
            toque_solta(e.xbutton.x, e.xbutton.y);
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
