/*
 * Teste automatizado do Brisa Masmorra (no PC, sem X): um "robô" joga várias partidas por toques simulados
 * (na tela: zonas e casas do mapa; e toques aleatórios no meio), desenhando cada passo numa superfície de imagem.
 * Confere invariantes a cada ação, o salvar/carregar e que nenhuma partida trava. Rodar com ASan/UBSan:
 *   scripts/testa-masmorra.sh   (compila com -fsanitize=address,undefined e roda)
 * Uso: teste-masmorra [partidas] [semente]
 */
#define main masmorra_main
#include "../src/masmorra.c"
#undef main

static int falhas;
#define CONFERE(c) do { if (!(c)) { fprintf(stderr, "FALHOU: %s (linha %d, turno %d, andar %d)\n", #c, __LINE__, J.turno, J.andar); falhas++; } } while (0)

static void confere(void) {
    CONFERE(J.hx > 0 && J.hy > 0 && J.hx < MW - 1 && J.hy < MH - 1);
    CONFERE(J.mapa[J.hy][J.hx] != PAREDE);
    CONFERE(J.hp <= J.hpmax);
    CONFERE(J.estado || J.hp > 0);
    CONFERE(J.nmon >= 0 && J.nmon <= MAXM && J.nit >= 0 && J.nit <= MAXI && J.nmoch >= 0 && J.nmoch <= MOCH);
    for (int i = 0; i < J.nmon; i++) {
        CONFERE(J.mapa[J.mon[i].y][J.mon[i].x] != PAREDE);
        CONFERE(!(J.mon[i].x == J.hx && J.mon[i].y == J.hy));
        for (int k = i + 1; k < J.nmon; k++) CONFERE(!(J.mon[i].x == J.mon[k].x && J.mon[i].y == J.mon[k].y));
    }
    for (int i = 0; i < J.nmoch; i++) CONFERE(J.mochila[i] > 0 && J.mochila[i] < NITENS && J.mochila[i] != I_AMULETO && J.qtd[i] >= 1);
    CONFERE(J.saciedade >= 0 && J.saciedade <= 1000);
}
/* toque na tela como o X faria: apertar → zona; soltar no mesmo lugar; depois anda até parar (desenhando) */
static int passos_total;
static void toque_tela(int x, int y) {
    desenha();
    int z = zona_em(x, y);
    solta(z, x, y);
    for (int i = 0; andando && i < 400; i++) { passo_auto(); desenha(); passos_total++; confere(); }
    CONFERE(!andando);
    andando = 0; desenha();
}
static void toque_zona(int id) {   /* acha a zona desenhada e toca no meio dela */
    desenha();
    for (int i = est_nz - 1; i >= 0; i--) if (est_z[i].id == id) { toque_tela(est_z[i].x + est_z[i].w / 2, est_z[i].y + est_z[i].h / 2); return; }
    CONFERE(!"zona não encontrada");
}
static void toque_casa(int cx, int cy) {   /* toca na casa se estiver na tela; senão usa a casa direto (rolagem é v2) */
    desenha(); camera();
    int sx = cx * CEL - cam_x + CEL / 2, sy = cy * CEL - cam_y + CEL / 2;
    if (sx >= 0 && sx < MAPW && sy >= 0 && sy < H) { toque_tela(sx, sy); return; }
    tocou_casa(cx, cy);
    for (int i = 0; andando && i < 400; i++) { passo_auto(); passos_total++; confere(); }
    andando = 0;
}
static int tem(int t) { for (int i = 0; i < J.nmoch; i++) if (J.mochila[i] == t) return i; return -1; }
static void usa_pela_mochila(int slot) { toque_zona(Z_MOCHILA); CONFERE(tela == 1); toque_zona(Z_SLOT + slot); if (tela == 1) toque_zona(Z_MOCH_FECHAR); }

/* uma ação do robô */
static void robo(void) {
    if (rnd() % 100 < 4) {   /* toque aleatório em qualquer lugar (inclui botões, menu, mochila) */
        int x = rnd() % W, y = rnd() % H; desenha(); int z = zona_em(x, y);
        if (z == Z_FECHAR || z == Z_SAIR || z == Z_FIM_SAIR) return;   /* sair: testado à parte */
        toque_tela(x, y); if (tela) toque_zona(tela == 1 ? Z_MOCH_FECHAR : tela == 3 ? Z_VOLTAR : Z_CONTINUAR);
        if (tela == 2) toque_zona(Z_CONTINUAR);
        return;
    }
    int s;
    if (J.hp * 10 < J.hpmax * 4 && (s = tem(I_CURA)) >= 0) { usa_pela_mochila(s); return; }
    if ((s = tem(I_VIGOR)) >= 0) { usa_pela_mochila(s); return; }
    if (J.saciedade < 200 && (s = tem(I_PAO)) >= 0) { usa_pela_mochila(s); return; }
    for (int i = 0; i < J.nmoch; i++) {
        int t = J.mochila[i];
        if ((ITEM[t].classe == C_ARMA && ITEM[t].b > ITEM[J.arma].b) || (ITEM[t].classe == C_ESCUDO && (!J.escudo || ITEM[t].a > ITEM[J.escudo].a))) { usa_pela_mochila(i); return; }
    }
    if (J.nmoch >= MOCH) { usa_pela_mochila(0); return; }   /* mochila cheia: gasta algo */
    /* monstro visível mais perto: ataca */
    int mm = -1, md = 999;
    for (int i = 0; i < J.nmon; i++) if (vis[J.mon[i].y][J.mon[i].x]) { int dd = MAX(abs(J.mon[i].x - J.hx), abs(J.mon[i].y - J.hy)); if (dd < md) { md = dd; mm = i; } }
    if (mm >= 0) { toque_casa(J.mon[mm].x, J.mon[mm].y); return; }
    if (J.hp * 10 < J.hpmax * 6) { desenha(); descansa(); return; }   /* "segurar Esperar" */
    /* itens vistos: vai pegar */
    for (int i = 0; i < J.nit; i++) if (J.visto[J.it[i].y][J.it[i].x] && J.nmoch < MOCH) { toque_casa(J.it[i].x, J.it[i].y); return; }
    /* fronteira da exploração mais perto; senão a escada */
    bfs(J.hx, J.hy, 1, 0, -1, -1);
    int bx = -1, by = -1, bd = 1 << 30;
    for (int y = 1; y < MH - 1; y++) for (int x = 1; x < MW - 1; x++) {
        if (dist[y][x] <= 0 || J.mapa[y][x] == PAREDE) continue;
        int fronteira = 0; for (int k = 0; k < 8; k++) if (!J.visto[y + DY8[k]][x + DX8[k]]) fronteira = 1;
        if (fronteira && dist[y][x] < bd) { bd = dist[y][x]; bx = x; by = y; }
    }
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) if (J.mapa[y][x] == ESCADA && J.visto[y][x] && (bx < 0 || J.turno % 3 == 0)) { bx = x; by = y; }
    if (bx >= 0) toque_casa(bx, by);
    else toque_zona(Z_ESPERAR);
}

int main(int argc, char **argv) {
    int partidas = argc > 1 ? atoi(argv[1]) : 20; uint32_t sem = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 10) : 1;
    setvbuf(stdout, NULL, _IOLBF, 0);   /* o LSan encerra sem descarregar o stdout */
    setenv("HOME", "/tmp", 0);
    tema_carrega(); W = 800; H = 480; MAPW = W - BARRA;
    sup = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H); cr = cairo_create(sup); carrega_folha(sup);
    caminhos(); le_recorde();
    printf("arte: %s\n", folha48 ? "Kenney Tiny Dungeon" : "formas simples (sem tiles.png)");
    int vitorias = 0, mortes_fome = 0, andar_soma = 0, acoes_total = 0, max_andar = 0;
    double t0 = agora();
    for (int p = 0; p < partidas; p++) {
        novo_jogo(sem * 7919 + p * 104729 + 1);
        int acoes = 0;
        int parado = 0, t_ant = J.turno;
        while (!J.estado && acoes < 6000) {
            if (parado >= 15) { toque_zona(Z_ESPERAR); parado = 0; }   /* o robô empacou (alvo sem efeito): passa o turno */
            robo(); confere(); acoes++;
            if (J.turno == t_ant) parado++; else { parado = 0; t_ant = J.turno; }
        }
        CONFERE(acoes < 6000);   /* partida não pode ficar presa */
        acoes_total += acoes; andar_soma += J.andar; if (J.andar > max_andar) max_andar = J.andar;
        if (J.estado == 2) vitorias++;
        if (!strcmp(J.causa, "Morreu de fome")) mortes_fome++;
        printf("partida %2d: %-30s andar %d nível %d monstros %3d turnos %5d ações %d\n", p + 1, J.causa, J.andar, J.nivel, J.mortes, J.turno, acoes);
        desenha();
        if (p == 0) { toque_zona(Z_DENOVO); CONFERE(J.estado == 0 && J.andar == 1); }   /* "Jogar de novo" pela tela */
    }
    double dt = agora() - t0;
    /* salvar e carregar: o mesmo estado volta igual */
    novo_jogo(4242); for (int i = 0; i < 200 && !J.estado; i++) robo();
    if (!J.estado) {
        static Jogo antes; antes = J; salva(); memset(&J, 0, sizeof J);
        CONFERE(carrega()); CONFERE(!memcmp(&antes, &J, sizeof J));
        /* arquivo estragado: não carrega */
        FILE *f = fopen(arq_salvo, "r+b"); if (f) { fseek(f, 0, SEEK_SET); fputc('X', f); fclose(f); }
        CONFERE(!carrega());
        f = fopen(arq_salvo, "wb"); if (f) { fputs("curto", f); fclose(f); } CONFERE(!carrega());
        unlink(arq_salvo);
    }
    /* sair: ✕ pede saída */
    sair = 0; toque_zona(Z_FECHAR); CONFERE(sair);
    printf("\n%d partidas, %d vitórias, %d mortes de fome, andar médio %.1f (máx. %d), %d ações, %d passos andando\n",
           partidas, vitorias, mortes_fome, (double)andar_soma / partidas, max_andar, acoes_total, passos_total);
    printf("tempo: %.1f s (%.2f ms por ação, com desenho)\n", dt, 1000 * dt / (acoes_total + passos_total));
    cairo_destroy(cr); cairo_surface_destroy(sup); cairo_surface_destroy(folha48); cairo_surface_destroy(folha16);
    cairo_debug_reset_static_data();
    printf(falhas ? "RESULTADO: %d FALHAS\n" : "RESULTADO: OK\n", falhas);
    return falhas != 0;
}
