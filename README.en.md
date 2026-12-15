[🇧🇷 Português](README.md) · 🇺🇸 English

# Brisa Masmorra

**A turn-based dungeon RPG made for your finger.** Tap the floor and the hero walks there. Tap a monster and the
hero goes to fight it. Go down eight freshly generated floors, level up, collect gold, trade with the merchant and
bring back the **Amulet of the Breeze** (*Amuleto da Brisa*). *Masmorra* means *dungeon* in Portuguese.

Written in plain C with cairo and Xlib for a 2012 tablet (one 1 GHz core, 512 MB of RAM, 800×480 screen). It uses
less than 20 MB of memory and leaves the CPU idle while you are not playing.

Part of **[Brisa OS](https://github.com/Brisa-OS/brisa-os)**, a lightweight, touch-first Linux system for the Ainol
Novo 7 tablet (Allwinner A13). It is available in the Brisa app store, under **Games**. The game text is in
Brazilian Portuguese.

<p align="center">
  <img src="docs/inicio.png" width="49%" alt="Start of the game: the hero in a dungeon room">
  <img src="docs/combate.png" width="49%" alt="Fighting a rat, with the damage shown over each one">
</p>

## How to play

No manual, keyboard or mouse needed:

| You tap… | The hero… |
|---|---|
| a floor tile | walks there along the shortest path, one step per turn; stops if an enemy shows up or if hit |
| a monster | walks to it and attacks |
| a chest | walks to it and opens it (careful: some of them bite) |
| the merchant | opens the shop |
| the stairs | walks there and goes down |
| the hero, or the health bar on the side panel | opens the character sheet |
| the message strip | opens the journal, which scrolls with your finger |

Items and coins are picked up by walking over them. **Drag your finger** to look around the map. The camera comes
back to the hero on the next step, or when you tap *Voltar ao herói* ("back to the hero").

The side panel always shows the floor, health, level, experience and gold, and has three big buttons:

- **Mochila** (backpack): tap an item to use or equip it. In *Largar* (drop) mode, a tap drops it on the floor.
- **Esperar** (wait): skips one turn. Hold it to rest until healed, or until an enemy appears.
- **Menu:** continue, journal, new game, how to play, save and quit.

The game **saves by itself** when you quit and on every new floor, and picks up where you left off.

## Features

- **Character progression.** Each defeated monster gives experience. On level up you pick 1 of 3 upgrades: Health,
  Strength, Defense, Accuracy or Critical hit. The character sheet shows your stats and equipment.
- **Gold and trading.** Coins lie on the floor, in chests and in monsters' pockets. A merchant shows up on floors 2,
  4 and 6. The shop has *Comprar* (buy, with stock that improves on deeper floors) and *Vender* (sell, at half price)
  tabs, big cards and a confirm button.
- **8 freshly generated floors,** with rooms, corridors and fog of war: you only see what is in sight, and you
  remember what you have already seen.
- **Monsters with simple tricks:** the bat flies erratically, the slime is slow, the spider poisons, the goblin is quick
  (sometimes acting twice per turn), the ghost dodges, the warlock throws sparks from afar, the ogre hits hard, and a chest may turn out
  to be a mimic. The demon guards the amulet on the last floor.
- **Items:**
  - consumables: healing and vigor potions, and bread (hunger is real);
  - scrolls: map, teleport and fire;
  - equipment: 7 weapons, 2 shields, 3 armors and 3 rings, with ▲ marking anything better than what you wear.
- **High score** for points and deepest floor.

<p align="center">
  <img src="docs/nivel.png" width="49%" alt="Level up screen with three upgrades to choose from">
  <img src="docs/ficha.png" width="49%" alt="Character sheet with stats and equipment">
</p>
<p align="center">
  <img src="docs/loja.png" width="49%" alt="Merchant, Buy tab, with the confirm button">
  <img src="docs/vender.png" width="49%" alt="Merchant, Sell tab">
</p>
<p align="center">
  <img src="docs/mochila.png" width="49%" alt="Backpack with equipment and stacked items">
  <img src="docs/bau.png" width="49%" alt="A chest and coins on the dungeon floor">
</p>
<p align="center">
  <img src="docs/diario.png" width="49%" alt="Scrollable message journal">
  <img src="docs/vitoria.png" width="49%" alt="Victory screen with the Amulet of the Breeze">
</p>

## Built for an old tablet

- **It only draws when something changes.** When idle, the program sleeps in `select()` with no timeout and runs no
  frame loop. While walking, it takes one step every 110 ms.
- **The art is scaled up once** (16 px pixel art × 3 = 48 px tiles) and kept on the X server, so drawing a tile is a
  plain copy.
- **Monsters and pathfinding** share one breadth-first search per turn. With diagonal moves costing 1, it finds the
  same paths as A*.
- **Imprecise touch:** buttons are 64 px or larger, and touch areas are bigger than what is drawn. Actions happen on
  release, and on the map the tile where the finger first landed counts (fingers slide when lifting).
- Saved games carry a version: a save from another version starts a new game with a notice, instead of crashing.

## Contents

- `src/masmorra.c`: the whole game (C + cairo + Xlib, with the shared library
  [brisa-base](https://github.com/Brisa-OS/brisa-base));
- `src/tiles.png` and `src/LICENCA-ARTE.txt`: the art (Kenney, CC0) and its license;
- `Config.in` and `masmorra.mk`: Buildroot package (BR2_EXTERNAL of `brisa-os`);
- `teste/teste-masmorra.c`: a bot that plays whole games through simulated touches (buying, selling, leveling up,
  chests, dropping, dragging) and checks the rules after every action, under AddressSanitizer and UBSan;
- `docs/`: the screenshots on this page (rendered by the game itself, in preview mode).

## Build

**On Brisa OS:** the package is built by `scripts/03-build-linux.sh` in `brisa-os` and goes to the store through the
recipe `buildroot-ext/loja/receitas/masmorra.receita`.

**On a Linux PC** (dependencies: cairo and Xlib):

```bash
git clone https://github.com/Brisa-OS/brisa-base
gcc -O2 -I brisa-base -DTILES_ARQ='"src/tiles.png"' -o masmorra src/masmorra.c \
    $(pkg-config --cflags --libs cairo x11) -lm
./masmorra                                    # opens full screen; Esc saves and quits
MASMORRA_PNG=shop.png MASMORRA_CENA=loja ./masmorra   # PNG preview, no window
```

Preview scenes: `inicio`, `andando`, `combate`, `mochila`, `largar`, `menu`, `ajuda`, `nivel`, `ficha`, `loja`,
`vender`, `mercador`, `bau`, `arrasto`, `diario`, `aviso`, `fome`, `fim`, `vitoria`, `andar8`.

On a PC you can also play with the keyboard: arrow keys or the numeric keypad (diagonals on 7/9/1/3) to walk, space
to wait, `I` for the backpack.

## Credits

- Art: **[Tiny Dungeon](https://kenney.nl/assets/tiny-dungeon)** by **Kenney** (www.kenney.nl), public domain
  ([CC0](http://creativecommons.org/publicdomain/zero/1.0/)). Thank you, Kenney! Coins, scrolls, rings, armor,
  stairs and the amulet are drawn in code.
- Inspired by **Pixel Dungeon** and **Shattered Pixel Dungeon**, which showed how fun a roguelike can be to play
  with a finger.

## Hardware

Brisa OS was built and tested on **one specific device**. Other hardware needs adapting (the DTS, U-Boot, drivers
and touch calibration are this tablet's), but the interface, the store and the apps do not depend on it: see
[which tablets are most likely to work](https://github.com/Brisa-OS/brisa-os/blob/main/docs/en/compatibility.md) and
[how to port it](https://github.com/Brisa-OS/brisa-os/blob/main/docs/en/porting.md).

| Item | Part |
|---|---|
| Tablet | **Ainol Novo 7 Rainbow** (7"), generic **SC3076N_V02** mainboard (revision V02, 2012; used by several brands) |
| SoC | **Allwinner A13** (sun5i): single **ARM Cortex-A8** core at 1 GHz, **Mali-400 MP1** GPU (Mesa/lima) |
| PMIC | X-Powers **AXP209** |
| RAM | **512 MB** DDR3 (2× SK Hynix H5TQ2G83EFR, 16-bit bus) |
| Storage | 4 GB **Hynix H27UBG8T2BTR** NAND (MLC, used in SLC mode = ~2 GB) + microSD |
| Display | 7" RGB LCD, **800×480**, LED backlight |
| Touch | capacitive, LT70020A1 sensor with a **Silead GSL1680** controller (I2C) |
| Wi-Fi | **Realtek RTL8188EUS** (USB, 802.11n; swapped in by the author, `rtl8xxxu` driver). Original: MediaTek MT7601U |
| Battery | 3.7 V, 2300 mAh |
| Buttons | Power, Volume −/+, Home (LRADC) |
| Ports | micro-USB OTG (also used in FEL mode for flashing), microSD, DC charger, headphones |

Details, board photos and the reverse-engineering diary (in Portuguese): [`docs/01-hardware.md`](https://github.com/Brisa-OS/brisa-os/blob/main/docs/01-hardware.md).

## Authors

Created together by **Alan Grossi** and **Claude** (Anthropic) in 2026: Alan defines the product, builds and tests
the hardware and approves every release; Claude, through Claude Code, writes the code, the build scripts and the
documentation. Commits carry both names.

## License

The code is **GPL-3.0 or later** (see `LICENSE`). The art in `src/tiles.png` is CC0 (see `src/LICENCA-ARTE.txt`).
