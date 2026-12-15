🇧🇷 Português · [🇺🇸 English](README.en.md)

# Brisa Masmorra

**Um RPG de masmorra por turnos feito para o dedo.** Toque no chão e o herói anda até lá. Toque num monstro e ele
vai lutar. Desça oito andares gerados na hora, suba de nível, junte ouro, negocie com o mercador e traga de volta o
**Amuleto da Brisa**.

Escrito em C puro com cairo e Xlib para um tablet de 2012 (1 núcleo a 1 GHz, 512 MB de RAM, tela de 800×480).
Usa menos de 20 MB de memória e fica com a CPU parada quando você não está jogando.

Faz parte do **[Brisa OS](https://github.com/Brisa-OS/brisa-os)**, um sistema Linux leve e feito para toque para o
tablet Ainol Novo 7 (Allwinner A13). Está na loja de aplicativos do Brisa, na categoria **Jogos**.

<p align="center">
  <img src="docs/inicio.png" width="49%" alt="Começo do jogo: o herói numa sala da masmorra">
  <img src="docs/combate.png" width="49%" alt="Combate com um rato, com o dano em cima de cada um">
</p>

## Como se joga

Não precisa de manual, nem de teclado ou mouse:

| Você toca em… | O herói… |
|---|---|
| uma casa do chão | anda até lá pelo caminho mais curto, um passo por turno; para se aparecer um inimigo ou se apanhar |
| um monstro | vai até ele e ataca |
| um baú | vai até ele e abre (cuidado: alguns mordem) |
| o mercador | abre a loja |
| a escada | anda até ela e desce |
| ele mesmo, ou a vida na barra lateral | abre a ficha do herói |
| a faixa de mensagens | abre o diário, que rola com o dedo |

Itens e moedas são pegos ao passar por cima. **Arraste o dedo** para olhar o mapa: a câmera volta ao herói no próximo
passo, ou ao tocar em *Voltar ao herói*.

A barra lateral mostra sempre o andar, a vida, o nível, a experiência e o ouro, e tem três botões grandes:

- **Mochila:** toque num item para usar ou equipar. No modo *Largar*, o toque solta o item no chão.
- **Esperar:** passa um turno. Segurado, descansa até curar ou até aparecer um inimigo.
- **Menu:** continuar, diário, novo jogo, como jogar, salvar e sair.

O jogo **salva sozinho** ao sair e a cada andar, e continua de onde parou.

## Recursos

- **Evolução do herói.** Cada monstro derrotado dá experiência. Ao subir de nível, você escolhe 1 entre 3 melhorias:
  Vida, Força, Defesa, Precisão ou Crítico. A ficha mostra os atributos e o equipamento.
- **Ouro e comércio.** Há moedas no chão, nos baús e nos bolsos dos monstros. O mercador aparece nos andares 2, 4 e 6.
  A loja tem as abas *Comprar* (o estoque melhora a cada andar) e *Vender* (metade do preço), com cartões grandes e
  um botão de confirmar.
- **8 andares gerados na hora,** com salas, corredores e névoa de guerra: você só vê o que está à vista e lembra do
  que já viu.
- **Monstros com manhas simples:** o morcego voa sem rumo, a gosma é lenta, a aranha envenena, o goblin é rápido
  (às vezes age duas vezes no turno), o fantasma se esquiva, o bruxo lança faíscas de longe, o ogro bate forte, e o baú
  pode ser um mímico. O demônio guarda o amuleto no último andar.
- **Itens:**
  - consumíveis: poções de cura e de vigor, e pão (a fome existe);
  - pergaminhos: mapa, teleporte e fogo;
  - equipamento: 7 armas, 2 escudos, 3 armaduras e 3 anéis, com ▲ marcando o que é melhor que o equipado.
- **Recorde** de pontos e do andar mais fundo.

<p align="center">
  <img src="docs/nivel.png" width="49%" alt="Tela de subir de nível com três melhorias para escolher">
  <img src="docs/ficha.png" width="49%" alt="Ficha do herói com atributos e equipamento">
</p>
<p align="center">
  <img src="docs/loja.png" width="49%" alt="Mercador, aba Comprar, com o botão de confirmar">
  <img src="docs/vender.png" width="49%" alt="Mercador, aba Vender">
</p>
<p align="center">
  <img src="docs/mochila.png" width="49%" alt="Mochila com equipamento e itens empilhados">
  <img src="docs/bau.png" width="49%" alt="Um baú e moedas no chão da masmorra">
</p>
<p align="center">
  <img src="docs/diario.png" width="49%" alt="Diário de mensagens rolável">
  <img src="docs/vitoria.png" width="49%" alt="Tela de vitória com o Amuleto da Brisa">
</p>

## Feito para um tablet antigo

- **Só desenha quando algo muda.** Parado, o programa dorme no `select()` sem prazo, sem laço de quadros. Andando, dá
  um passo a cada 110 ms.
- **A arte é ampliada uma vez só** (pixel art de 16 px × 3 = casas de 48 px) e fica no servidor X. Desenhar uma casa
  é uma cópia simples.
- **Monstros e caminhos** usam uma busca em largura por turno para todos (com custo 1 também na diagonal, dá o mesmo
  caminho que o A*).
- **Toque impreciso:** botões de 64 px ou mais e áreas de toque maiores que o desenho. A ação acontece ao soltar, e no
  mapa vale a casa onde o dedo encostou (o dedo escorrega ao soltar).
- O jogo salvo tem versão: um salvo de outra versão vira jogo novo com um aviso, sem derrubar o programa.

## Conteúdo

- `src/masmorra.c`: o jogo inteiro (C + cairo + Xlib, com a biblioteca comum
  [brisa-base](https://github.com/Brisa-OS/brisa-base));
- `src/tiles.png` e `src/LICENCA-ARTE.txt`: a arte (Kenney, CC0) e a sua licença;
- `Config.in` e `masmorra.mk`: pacote do Buildroot (BR2_EXTERNAL do `brisa-os`);
- `teste/teste-masmorra.c`: um robô que joga partidas inteiras por toques simulados (comprar, vender, subir de nível,
  baús, largar, arrastar), conferindo regras a cada ação, com AddressSanitizer e UBSan;
- `docs/`: as capturas desta página (geradas pelo próprio jogo, no modo prévia).

## Compilar

**No Brisa OS:** o pacote entra pelo `scripts/03-build-linux.sh` do `brisa-os` e vai para a loja pela receita
`buildroot-ext/loja/receitas/masmorra.receita`.

**Num PC com Linux** (dependências: cairo e Xlib):

```bash
git clone https://github.com/Brisa-OS/brisa-base
gcc -O2 -I brisa-base -DTILES_ARQ='"src/tiles.png"' -o masmorra src/masmorra.c \
    $(pkg-config --cflags --libs cairo x11) -lm
./masmorra                                    # abre em tela cheia; Esc salva e sai
MASMORRA_PNG=loja.png MASMORRA_CENA=loja ./masmorra   # prévia em PNG, sem abrir janela
```

Cenas da prévia: `inicio`, `andando`, `combate`, `mochila`, `largar`, `menu`, `ajuda`, `nivel`, `ficha`, `loja`,
`vender`, `mercador`, `bau`, `arrasto`, `diario`, `aviso`, `fome`, `fim`, `vitoria`, `andar8`.

No PC também dá para jogar pelo teclado: setas ou teclado numérico (diagonais no 7/9/1/3) para andar, espaço para
esperar, `I` para a mochila.

## Créditos

- Arte: **[Tiny Dungeon](https://kenney.nl/assets/tiny-dungeon)**, de **Kenney** (www.kenney.nl), domínio público
  ([CC0](http://creativecommons.org/publicdomain/zero/1.0/)). Obrigado, Kenney! Moedas, pergaminhos, anéis,
  armaduras, escada e amuleto são desenhados no código.
- Inspirado em **Pixel Dungeon** e **Shattered Pixel Dungeon**, que mostraram como um roguelike pode ser gostoso de
  jogar com o dedo.

## Hardware

O Brisa OS foi feito e testado em **um aparelho específico**. Em outro hardware precisa de adaptação (DTS, U-Boot,
drivers e calibração do touch são deste tablet), mas a interface, a loja e os apps independem dele: veja
[quais tablets têm mais chance](https://github.com/Brisa-OS/brisa-os/blob/main/docs/15-compatibilidade.md) e
[como portar](https://github.com/Brisa-OS/brisa-os/blob/main/docs/16-portar-para-outra-placa.md).

| Item | Peça |
|---|---|
| Tablet | **Ainol Novo 7 Rainbow** (7"), placa-mãe genérica **SC3076N_V02** (revisão V02, 2012; usada por várias marcas) |
| SoC | **Allwinner A13** (sun5i): 1 núcleo **ARM Cortex-A8** a 1 GHz, GPU **Mali-400 MP1** (Mesa/lima) |
| PMIC | X-Powers **AXP209** |
| RAM | **512 MB** DDR3 (2× SK Hynix H5TQ2G83EFR, barramento de 16 bits) |
| Armazenamento | NAND **Hynix H27UBG8T2BTR** de 4 GB (MLC, usada em modo SLC = ~2 GB) + microSD |
| Tela | LCD RGB de 7", **800×480**, backlight de LEDs |
| Touch | capacitivo, sensor LT70020A1 com controlador **Silead GSL1680** (I2C) |
| Wi-Fi | **Realtek RTL8188EUS** (USB, 802.11n; trocado pelo autor, driver `rtl8xxxu`). Original: MediaTek MT7601U |
| Bateria | 3,7 V, 2300 mAh |
| Botões | Liga, Volume −/+, Home (LRADC) |
| Conectores | micro-USB OTG (também usado no modo FEL para gravação), microSD, carregador DC, fone |

Detalhes, fotos da placa e o diário da engenharia reversa: [`docs/01-hardware.md`](https://github.com/Brisa-OS/brisa-os/blob/main/docs/01-hardware.md).

## Autores

Criado em parceria por **Alan Grossi** e **Claude** (Anthropic), em 2026: o Alan define o produto, monta e testa o
hardware e aprova cada versão; o Claude, pelo Claude Code, escreve o código, os scripts de build e a documentação.
Os commits levam os dois nomes.

## Licença

O código é **GPL-3.0 ou posterior** (veja `LICENSE`). A arte em `src/tiles.png` é CC0 (veja `src/LICENCA-ARTE.txt`).
