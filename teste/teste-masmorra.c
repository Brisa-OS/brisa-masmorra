/*
 * Teste automatizado do Brisa Masmorra 2 (no PC, sem X): um "robô" joga várias partidas por toques simulados
 * (apertar/mover/soltar como o X faz: zonas, casas do mapa, arrastos e toques aleatórios), desenhando cada passo
 * numa superfície de imagem. Exercita: andar, lutar, subir de nível com escolha, ficha, baús, ouro, mercador
 * (comprar e vender), largar itens, pergaminhos/anéis/armaduras, arrastar o mapa, diário rolável, salvar/carregar
 * e o salvo da v1 (deve virar jogo novo com aviso). Confere invariantes a cada ação e que nenhuma partida trava.
 *   scripts/testa-masmorra.sh   (compila com -fsanitize=address,undefined e roda)
 * Uso: teste-masmorra [partidas] [semente]
 */
#define main masmorra_main
#include "../src/masmorra.c"
#undef main

static int falhas;
#define CONFERE(c) do { if (!(c)) { fprintf(stderr, "FALHOU: %s (linha %d, turno %d, andar %d)\n", #c, __LINE__, J.turno, J.andar); falhas++; } } while (0)
static int n_compras, n_vendas, n_niveis, n_baus, n_mimicos, n_largou, n_arrastos, n_diario, n_pergaminhos, n_ficha;

static void confere(void) {
    CONFERE(J.hx > 0 && J.hy > 0 && J.hx < MW - 1 && J.hy < MH - 1);
    CONFERE(J.mapa[J.hy][J.hx] != PAREDE);
    CONFERE(J.hp <= J.hpmax);
    CONFERE(J.estado || J.hp > 0);
    CONFERE(J.ouro >= 0 && J.escolhas >= 0);
    CONFERE(J.nmon >= 0 && J.nmon <= MAXM && J.nit >= 0 && J.nit <= MAXI && J.nmoch >= 0 && J.nmoch <= MOCH);
    for (int i = 0; i < J.nmon; i++) {
        CONFERE(J.mapa[J.mon[i].y][J.mon[i].x] != PAREDE);
        CONFERE(!(J.mon[i].x == J.hx && J.mon[i].y == J.hy));
        CONFERE(!mercador_em(J.mon[i].x, J.mon[i].y));
        for (int k = i + 1; k < J.nmon; k++) CONFERE(!(J.mon[i].x == J.mon[k].x && J.mon[i].y == J.mon[k].y));
    }
    CONFERE(!mercador_em(J.hx, J.hy) && bau_em(J.hx, J.hy) < 0);
    for (int i = 0; i < J.nmoch; i++) CONFERE(item_ok(J.mochila[i]) && J.mochila[i] != I_AMULETO && J.mochila[i] != I_OURO && J.mochila[i] != I_BAU && J.qtd[i] >= 1);
    for (int k = 0; k < 4; k++) CONFERE(!J.equip[k] || slot_de(J.equip[k]) == k);
    CONFERE(J.saciedade >= 0 && J.saciedade <= 1000);
    CONFERE(J.nmsg >= 0 && J.nmsg <= NDIARIO);
}
/* toque na tela como o X faria: apertar → (mover) → soltar; depois anda até parar (desenhando) */
static int passos_total;
static void anda_ate_parar(void) {
    for (int i = 0; andando && i < 400; i++) { passo_auto(); desenha(); passos_total++; confere(); }
    CONFERE(!andando);
    andando = 0;
}
static void toque_tela(int x, int y) {
    desenha(); toque_aperta(x, y); toque_solta(x, y); anda_ate_parar(); desenha();
}
static void arrasto(int x0, int y0, int x1, int y1) {   /* dedo que desliza: não pode andar nem agir */
    if ((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0) < 60 * 60) y1 = y0 + (y1 >= y0 ? 80 : -80);   /* curto demais seria um toque */
    desenha(); int turno = J.turno, hx = J.hx, hy = J.hy;
    toque_aperta(x0, y0);
    for (int k = 1; k <= 6; k++) if (toque_move(x0 + (x1 - x0) * k / 6, y0 + (y1 - y0) * k / 6)) desenha();
    toque_solta(x1, y1); desenha();
    CONFERE(J.turno == turno && J.hx == hx && J.hy == hy && !andando);
}
static int acha_zona(int id, int *x, int *y) {
    desenha();
    for (int i = est_nz - 1; i >= 0; i--) if (est_z[i].id == id) { *x = est_z[i].x + est_z[i].w / 2; *y = est_z[i].y + est_z[i].h / 2; return 1; }
    return 0;
}
static void toque_zona(int id) {   /* acha a zona desenhada e toca no meio dela */
    int x, y; if (acha_zona(id, &x, &y)) toque_tela(x, y); else { fprintf(stderr, "zona %d não encontrada (tela %d)\n", id, tela); falhas++; }
}
static void toque_casa(int cx, int cy) {   /* toca na casa se estiver na tela; senão arrasta o mapa até ela aparecer */
    desenha(); camera();
    int sx = cx * CEL - cam_x + CEL / 2, sy = cy * CEL - cam_y + CEL / 2;
    if (sx >= 0 && sx < MAPW && sy >= 0 && sy < H - MSGH) { toque_tela(sx, sy); return; }
    /* fora da tela: arrasta o mapa na direção dela (como uma pessoa faria) e toca */
    int dx = MAX(-200, MIN(200, (MAPW / 2 - sx))), dy = MAX(-150, MIN(150, ((H - MSGH) / 2 - sy)));
    arrasto(MAPW / 2, (H - MSGH) / 2, MAPW / 2 + dx, (H - MSGH) / 2 + dy); n_arrastos++;
    desenha(); camera(); sx = cx * CEL - cam_x + CEL / 2; sy = cy * CEL - cam_y + CEL / 2;
    if (sx >= 0 && sx < MAPW && sy >= 0 && sy < H - MSGH) { toque_tela(sx, sy); return; }
    tocou_casa(cx, cy); anda_ate_parar();   /* ainda fora: usa a casa direto */
}
static int ign_x[32], ign_y[32], n_ign, ign_andar, ultimo_mercador = -100;
static int ignorado(int x, int y) { if (ign_andar != J.andar) { n_ign = 0; ign_andar = J.andar; } for (int i = 0; i < n_ign; i++) if (ign_x[i] == x && ign_y[i] == y) return 1; return 0; }
static void toque_alvo(int x, int y) {   /* toca num alvo; se nada acontecer (nem turno, nem passo), passa a ignorá-lo neste andar */
    int t = J.turno, hx = J.hx, hy = J.hy, nm = J.nit; toque_casa(x, y);
    if (J.turno == t && J.hx == hx && J.hy == hy && J.nit == nm && tela == T_JOGO && n_ign < 32) { ign_x[n_ign] = x; ign_y[n_ign++] = y; }
}
static int tem(int t) { for (int i = 0; i < J.nmoch; i++) if (J.mochila[i] == t) return i; return -1; }
static void usa_pela_mochila(int slot) {
    int t = J.mochila[slot];
    toque_zona(Z_MOCHILA); CONFERE(tela == T_MOCHILA); toque_zona(Z_SLOT + slot);
    if (ITEM[t].classe == C_PERGAMINHO) n_pergaminhos++;
    if (tela == T_MOCHILA) toque_zona(Z_MOCH_FECHAR);
}
static int melhor_que_equipado(int t) {
    int sl = slot_de(t); if (sl < 0) return 0;
    int e = J.equip[sl];
    if (sl == 0) return ITEM[t].b > (e ? ITEM[e].b : 2);
    if (sl == 3) return !e;
    return !e || ITEM[t].a > ITEM[e].a;
}
static int inutil(int t) {   /* para vender/largar: equipamento pior que o usado */
    int sl = slot_de(t); return sl >= 0 && !melhor_que_equipado(t);
}
static void loja_robo(void) {   /* com a loja aberta: vende o inútil, compra o que der */
    CONFERE(tela == T_LOJA);
    toque_zona(Z_ABA + 1);
    for (int v = 0; v < 6; v++) {
        int s = -1; for (int i = 0; i < J.nmoch; i++) if (inutil(J.mochila[i]) || (J.mochila[i] == I_PAO && J.qtd[i] > 3)) { s = i; break; }
        if (s < 0) break;
        int ouro = J.ouro; if (sel != s) toque_zona(Z_CARTAO + s); CONFERE(sel == s); toque_zona(Z_CONFIRMA); CONFERE(J.ouro > ouro); n_vendas++;
    }
    toque_zona(Z_ABA);
    for (int k = NEST - 1; k >= 0; k--) {
        int t = J.estoque[k]; if (!t || ITEM[t].valor > J.ouro || J.nmoch >= MOCH) continue;
        if (slot_de(t) >= 0 && !melhor_que_equipado(t)) continue;
        int ouro = J.ouro; toque_zona(Z_CARTAO + k); toque_zona(Z_CONFIRMA); CONFERE(J.ouro == ouro - ITEM[t].valor); CONFERE(J.estoque[k] == 0); n_compras++;
    }
    /* tentar comprar sem ouro: não pode gastar */
    for (int k = 0; k < NEST; k++) if (J.estoque[k] && ITEM[J.estoque[k]].valor > J.ouro) { int o = J.ouro; toque_zona(Z_CARTAO + k); toque_zona(Z_CONFIRMA); CONFERE(J.ouro == o); break; }
    toque_zona(Z_LOJA_FECHAR); CONFERE(tela == T_JOGO);
}

/* uma ação do robô */
static void robo(void) {
    if (J.escolhas) {   /* subiu de nível: escolhe uma das 3 */
        int nv = J.escolhas; toque_zona(Z_OPCAO + (int)(rnd() % 3)); CONFERE(J.escolhas == nv - 1); n_niveis++; return;
    }
    if (tela == T_AVISO) { toque_zona(Z_OK); return; }
    if (tela == T_LOJA) { loja_robo(); return; }
    if (rnd() % 100 < 4) {   /* toque aleatório em qualquer lugar (inclui botões, menu, mochila, ficha, diário) */
        int x = rnd() % W, y = rnd() % H; desenha(); int z = zona_em(x, y);
        if (z == Z_FECHAR || z == Z_SAIR || z == Z_FIM_SAIR || z == Z_LARGAR || z == Z_NOVO) return;   /* sair/recomeçar/largar: à parte */
        toque_tela(x, y);
        if (tela == T_DIARIO) { arrasto(300, 150, 300, 380); n_diario++; }
        if (tela == T_FICHA) n_ficha++;
        if (tela == T_LOJA) { loja_robo(); return; }
        if (tela) toque_zona(tela == T_MOCHILA ? Z_MOCH_FECHAR : tela == T_AJUDA ? Z_VOLTAR : tela == T_FICHA ? Z_FICHA_FECHAR : tela == T_DIARIO ? Z_DIARIO_FECHAR : Z_CONTINUAR);
        if (tela == T_MENU) toque_zona(Z_CONTINUAR);
        return;
    }
    if (rnd() % 100 < 2) { arrasto(200, 200, 200 + (int)(rnd() % 300) - 150, 200 + (int)(rnd() % 200) - 100); n_arrastos++;
        if (pan_x || pan_y) toque_zona(Z_CENTRO);
        CONFERE(!pan_x && !pan_y); return; }
    int s;
    if ((J.hp * 10 < J.hpmax * 4 || J.veneno > 2) && (s = tem(I_CURA)) >= 0) { usa_pela_mochila(s); return; }
    if ((s = tem(I_VIGOR)) >= 0) { usa_pela_mochila(s); return; }
    if (J.saciedade < 200 && (s = tem(I_PAO)) >= 0) { usa_pela_mochila(s); return; }
    if ((s = tem(I_P_MAPA)) >= 0) { usa_pela_mochila(s); return; }
    if (monstros_visiveis() && __builtin_popcountll(monstros_visiveis()) >= 2 && (s = tem(I_P_FOGO)) >= 0) { usa_pela_mochila(s); return; }
    if (J.hp * 10 < J.hpmax * 3 && monstros_visiveis() && (s = tem(I_P_TELE)) >= 0) { usa_pela_mochila(s); return; }
    for (int i = 0; i < J.nmoch; i++) if (melhor_que_equipado(J.mochila[i])) { usa_pela_mochila(i); return; }
    if (J.nmoch >= MOCH - 1 || rnd() % 100 < 3) {   /* mochila quase cheia (ou às vezes): larga o pior (modo Largar) */
        for (int i = 0; i < J.nmoch; i++) if (inutil(J.mochila[i])) {
            int n = J.nmoch, q = J.qtd[i]; toque_zona(Z_MOCHILA); toque_zona(Z_LARGAR); CONFERE(modo_largar);
            toque_zona(Z_SLOT + i); CONFERE(J.nmoch == n - 1 || q > 1 || !strncmp(J.msg[J.nmsg - 1], "Não há lugar", 12));
            toque_zona(Z_MOCH_FECHAR); n_largou++; return;
        }
    }
    if (J.mx >= 0 && J.ouro >= 15 && J.turno - ultimo_mercador > 60 && !ignorado(J.mx, J.my)) {   /* vai ao mercador */
        toque_alvo(J.mx, J.my); if (tela == T_LOJA) ultimo_mercador = J.turno; return; }
    /* monstro visível mais perto: ataca */
    int mm = -1, md = 999;
    for (int i = 0; i < J.nmon; i++) if (vis[J.mon[i].y][J.mon[i].x]) { int dd = MAX(abs(J.mon[i].x - J.hx), abs(J.mon[i].y - J.hy)); if (dd < md) { md = dd; mm = i; } }
    if (mm >= 0) { toque_casa(J.mon[mm].x, J.mon[mm].y); return; }
    if (J.hp * 10 < J.hpmax * 6) { desenha(); descansa(); return; }   /* "segurar Esperar" */
    /* itens/baús vistos: vai pegar/abrir */
    for (int i = 0; i < J.nit; i++) if (J.visto[J.it[i].y][J.it[i].x] && !ignorado(J.it[i].x, J.it[i].y) && (J.nmoch < MOCH || J.it[i].tipo == I_OURO || J.it[i].tipo == I_BAU)) {
        if (J.it[i].tipo == I_BAU) { n_baus++; if (J.it[i].n) n_mimicos++; }
        toque_alvo(J.it[i].x, J.it[i].y); return;
    }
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

static void grava_bytes(const char *arq, const void *p, size_t n) { FILE *f = fopen(arq, "wb"); if (f) { fwrite(p, 1, n, f); fclose(f); } }

int main(int argc, char **argv) {
    int partidas = argc > 1 ? atoi(argv[1]) : 20; uint32_t sem = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 10) : 1;
    setvbuf(stdout, NULL, _IOLBF, 0);   /* o LSan encerra sem descarregar o stdout */
    setenv("HOME", "/tmp", 0);
    tema_carrega(); W = 800; H = 480; MAPW = W - BARRA;
    sup = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H); cr = cairo_create(sup); carrega_folha(sup);
    caminhos(); le_recorde();
    printf("arte: %s\n", folha48 ? "Kenney Tiny Dungeon" : "formas simples (sem tiles.png)");
    int vitorias = 0, andar_soma = 0, acoes_total = 0, max_andar = 0, nivel_soma = 0, turnos_soma = 0;
    double t0 = agora();
    for (int p = 0; p < partidas; p++) {
        novo_jogo(sem * 7919 + p * 104729 + 1);
        int acoes = 0, parado = 0, t_ant = J.turno;
        while (!J.estado && acoes < 8000) {
            if (parado >= 15) { toque_zona(Z_ESPERAR); parado = 0; }   /* o robô empacou (alvo sem efeito): passa o turno */
            robo(); confere(); acoes++;
            if (J.turno == t_ant) parado++; else { parado = 0; t_ant = J.turno; }
        }
        CONFERE(acoes < 8000);   /* partida não pode ficar presa */
        acoes_total += acoes; andar_soma += J.andar; nivel_soma += J.nivel; turnos_soma += J.turno; if (J.andar > max_andar) max_andar = J.andar;
        if (J.estado == 2) vitorias++;
        printf("partida %2d: %-30s andar %d nível %2d monstros %3d ouro %4d turnos %5d ações %d\n", p + 1, J.causa, J.andar, J.nivel, J.mortes, J.ouro_total, J.turno, acoes);
        desenha();
        if (p == 0) { toque_zona(Z_DENOVO); CONFERE(J.estado == 0 && J.andar == 1); }   /* "Jogar de novo" pela tela */
    }
    double dt = agora() - t0;
    /* salvar e carregar: o mesmo estado volta igual */
    novo_jogo(4242); for (int i = 0; i < 200 && !J.estado; i++) robo();
    if (!J.estado) {
        static Jogo antes; antes = J; salva(); memset(&J, 0, sizeof J);
        CONFERE(carrega() == 1); CONFERE(!memcmp(&antes, &J, sizeof J));
        FILE *f = fopen(arq_salvo, "r+b"); if (f) { fputc('X', f); fclose(f); }   /* estragado: não carrega */
        CONFERE(carrega() == 0);
        grava_bytes(arq_salvo, "curto", 5); CONFERE(carrega() == 0);
    }
    /* salvo da v1 (cabeçalho MASM, versão 1, tamanho da v1): jogo novo com aviso, sem cair */
    { uint32_t v1[1200] = {MAGIA, 1, 4724, 99}; grava_bytes(arq_salvo, v1, 4724);
      abre_jogo(); CONFERE(tela == T_AVISO && J.andar == 1 && J.estado == 0); toque_zona(Z_OK); CONFERE(tela == T_JOGO);
      const char *v1real = getenv("SALVO_V1");   /* arquivo salvo de verdade pela v1 (o script gera) */
      if (v1real) { FILE *a = fopen(v1real, "rb"), *b = fopen(arq_salvo, "wb"); int c; if (a && b) while ((c = fgetc(a)) != EOF) fputc(c, b);
          if (a) fclose(a);
          if (b) fclose(b);
          tela = T_JOGO; abre_jogo(); CONFERE(tela == T_AVISO); printf("salvo real da v1: aviso OK\n"); }
      unlink(arq_salvo); }
    /* sair: ✕ pede saída */
    sair = 0; toque_zona(Z_FECHAR); CONFERE(sair);
    printf("\n%d partidas, %d vitórias, andar médio %.1f (máx. %d), nível médio %.1f, %.0f turnos por partida\n",
           partidas, vitorias, (double)andar_soma / partidas, max_andar, (double)nivel_soma / partidas, (double)turnos_soma / partidas);
    printf("exercitado: %d níveis escolhidos, %d compras, %d vendas, %d baús (%d mímicos), %d largados, %d pergaminhos, %d arrastos, %d diários, %d fichas\n",
           n_niveis, n_compras, n_vendas, n_baus, n_mimicos, n_largou, n_pergaminhos, n_arrastos, n_diario, n_ficha);
    printf("%d ações, %d passos andando; tempo: %.1f s (%.2f ms por ação, com desenho)\n", acoes_total, passos_total, dt, 1000 * dt / (acoes_total + passos_total));
    CONFERE(n_niveis > 0 && n_compras > 0 && n_vendas > 0 && n_baus > 0 && n_arrastos > 0);
    cairo_destroy(cr); cairo_surface_destroy(sup); cairo_surface_destroy(folha48); cairo_surface_destroy(folha16);
    cairo_debug_reset_static_data();
    printf(falhas ? "RESULTADO: %d FALHAS\n" : "RESULTADO: OK\n", falhas);
    return falhas != 0;
}
