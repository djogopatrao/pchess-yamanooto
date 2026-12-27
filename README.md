# PChess em rede para MSX2

Xadrez para dois MSX2 (ou melhor) pela internet, na mesma rede local ou no mesmo MSX. Pela internet, joga também
contra o PChess original do MSXPi. São duas versões do mesmo jogo, que jogam uma contra a outra:

| Versão | Onde roda | Rede |
|---|---|---|
| `yamanooto-pchess.uf2` | cartucho PicoVerse 2350 | firmware `yamanooto-rede` e o módulo WiFi do cartucho |
| `PCHESSU.COM` | MSX-DOS 1 ou 2 | UNAPI TCP/IP; feito para o WiFi do SM-X |

*English: a two-player chess game over the internet (through IRC) or a LAN for MSX2, based on Ronivon Costa's PChess for MSXPi. It runs as a
PicoVerse 2350 cartridge image or as an MSX-DOS program over TCP/IP UNAPI. The game itself is in English.*

## Créditos

**O PChess é de [Ronivon Costa](https://github.com/costarc)** (RCC), do projeto
[MSXPi](https://github.com/costarc/MSXPi), licença MIT. Vêm dele o jogo, o desenho das peças e das
telas, as regras de xadrez e as mensagens da partida (`PCH1`). Esta é uma adaptação independente: problemas aqui não
são do MSXPi.

O que mudou em relação ao original:

- ROM de 32 KB para o cartucho, além do programa de MSX-DOS;
- salas na rede local por UDP, sem servidor; pela internet, as salas de IRC do original;
- rotinas próprias de BIOS e VDP no lugar da biblioteca Fusion-C;
- sem o adversário do servidor (Stockfish) e sem o saguão público do IRC (`#msxpi`).

Também depende do trabalho de:

- [PicoVerse](https://github.com/cristianoag/msx-picoverse-public), de cristianoag: o cartucho e o firmware
  Yamanooto, em que o `yamanooto-rede` se baseia;
- Oduvaldo Pavan Junior ([ducasp](https://github.com/ducasp/MSX-Development)): a BIOS UNAPI do SM-X e o
  firmware do módulo WiFi;
- Konamiman: a [especificação UNAPI](https://github.com/Konamiman/MSX-UNAPI-specification).

## Fazer funcionar

### 1. Baixar

Os arquivos prontos estão em [Releases](https://github.com/djogopatrao/pchess-yamanooto/releases): `yamanooto-pchess.uf2`
para o cartucho, `pchess.rom` (só a ROM), `PCHESSU.COM` para MSX-DOS e um zip com tudo.

<details><summary>Ou compilar</summary>

Os passos foram feitos em Linux. Precisa de Python 3.10 ou mais novo e do [SDCC](https://sdcc.sourceforge.net) 4.6. Clone o jogo e, ao lado
dele, o firmware:

    git clone https://github.com/djogopatrao/pchess-yamanooto.git
    git clone -b yamanooto-rede https://github.com/djogopatrao/msx-picoverse-public.git
    cd pchess-yamanooto
    python3 montar.py

Se o `sdcc` não está no PATH, indique a pasta: `python3 montar.py --sdcc /caminho/sdcc/bin`.

Os resultados ficam em `out/`. Só para a ROM e o `PCHESSU.COM`, o código do firmware não é necessário.

</details>

A ROM sozinha só joga em rede num cartucho com o firmware `yamanooto-rede` (pela internet, da 1.2 em diante); em outro, serve para a partida local.

### 2a. No cartucho PicoVerse 2350

Precisa do módulo WiFi (ESP-01) no cartucho.

1. **Configure o WiFi uma vez**, com o firmware Explorer do PicoVerse: **F4** abre a configuração. A rede e a
   senha ficam guardadas no módulo; este jogo não as pede. Ver a
   [documentação do WiFi](https://github.com/cristianoag/msx-picoverse-public/blob/main/docs/msx-picoverse-2350-wifi.md).
2. Com o cartucho **fora do MSX**, segure BOOTSEL e ligue o cabo USB ao computador.
3. Copie `yamanooto-pchess.uf2` para a unidade que aparecer. Isso **substitui o firmware** que está no cartucho; para
   voltar, grave de novo o anterior.
4. Ponha o cartucho no MSX desligado e ligue.

### 2b. No SM-X, em MSX-DOS

1. Configure o WiFi no menu do SM-X: **F1** ao ligar.
2. Copie `PCHESSU.COM` para o cartão e rode `PCHESSU`.

Outras UNAPI TCP/IP com UDP devem servir, mas não foram ensaiadas.

### 3. Jogar

1. Nos dois MSX, tecle **2** e Return. Eles entram na sala `MSX`, se acham em alguns segundos e a partida
   começa. Para usar outra sala, digite o mesmo nome nos dois.
2. Pela internet: tecle **3** e o nome da sala, igual nos dois. Entrar leva uns 15
   segundos. Escolha um nome que ninguém mais usaria: qualquer um com o mesmo nome entra.
3. Setas ou joystick movem o cursor; espaço ou botão escolhe a peça e o destino. Também dá para
   digitar: `e2e4`, `Nf3`, `O-O`, `a7a8n`.

| Tecla | |
|---|---|
| **1** | partida local, dois jogadores no mesmo MSX |
| **2** | sala na rede local; depois de uma partida, revanche |
| **3** | sala pela internet; depois de uma partida, revanche |
| **TAB** | conversa |
| **ESC** | menu: jogo novo (na sala, revanche, depois do fim), empate, desistência, virar o tabuleiro; em MSX-DOS, sair |

### Se não funcionar

| Na tela | O que é |
|---|---|
| `WAITING FOR WIFI` | o módulo não está na rede: confira a configuração do WiFi |
| `CONNECTING...` | entrando no servidor da internet, até 60 s; no SM-X, também o rádio ligando, até 10 s |
| `NO CONNECTION TO IRC SERVER` | sem internet, ou o servidor `irc.libera.chat` está fora do ar |
| `CONNECTION LOST - RETRYING` | a internet caiu. O cartucho volta sozinho, e a partida continua |
| `CONNECTION LOST` | o mesmo em MSX-DOS, onde a partida acaba. Entre na sala de novo |
| `SSL ERROR - RETRYING` | a conexão cifrada falhou; se insistir, atualize o firmware do módulo WiFi |
| `BAD SERVER CERTIFICATE` | quem respondeu não é o servidor certo; o cartucho não entra |
| `CARTRIDGE FIRMWARE HAS NO INTERNET` | o firmware `yamanooto-rede` é anterior à 1.2: grave o `yamanooto-pchess.uf2` |
| `SERVER REQUIRES AN IRC ACCOUNT` | o servidor às vezes exige conta registrada, que o jogo não tem: tente mais tarde |
| `SEARCHING` | ninguém na sala: confira se o nome é igual e se os dois estão na mesma rede. Alguns roteadores isolam os aparelhos WiFi uns dos outros ("isolamento de AP") |
| `IS FULL - WAITING` | a sala já tem dois; você entra quando um sair |
| `OPPONENT NOT RESPONDING` | o outro sumiu; a partida continua se ele voltar à rede. Quem desliga o MSX perde a partida |
| `NO NETWORK CARTRIDGE` | a ROM não achou o firmware `yamanooto-rede`: só há partida local. Ela não usa UNAPI; no SM-X, rode o `PCHESSU.COM` |
| `NO TCP/IP UNAPI FOUND` | não há UNAPI TCP/IP instalada no MSX |

Para testar com um MSX só, o PC pode ser o adversário. Precisa do `gcc` e do código do firmware ao lado:

    python3 adversario.py                         # rede local, sala MSX: joga sozinho
    python3 adversario.py --internet --sala NOME  # pela internet (tecla 3 no MSX)
    python3 adversario.py --internet --eu         # você joga pelo teclado do PC

Com `--eu`, digite os lances (`e2e4`, `Nf3`) ou `/fala oi`, `/empate`, `/desisto`, `/revanche` e `/sair`.

## Rede (`fonte/sala.c`)

UDP pelas portas `0x5C` e `0x5D`. O nome da sala define a porta UDP (45000 a 61383). Quem entra anuncia
na rede local a cada segundo; o firmware fica com o primeiro que ouvir, e a sala procura de novo se
não for alguém dela. Por cima, uma mensagem por vez, numerada, repetida a cada 1/3 s até a
confirmação. As mensagens da partida são as `PCH1` do MSXPi, com o resumo da posição em cada lance.

Sala cheia: quem joga pela UNAPI ouve o terceiro e responde. O cartucho só ouve o par; entre dois
cartuchos, um deles, a cada 10 s e com a rede parada, avisa a rede toda e volta ao par (menos de 1 s).
Por isso o aviso pode levar uns 10 s.

## Internet (`fonte/irc.c`)

Usa o [protocolo de salas do
MSXPi](https://github.com/costarc/MSXPi/blob/main/documents/PCHESS-IRC.md): o canal `#pchess-<sala>` em
`irc.libera.chat`. No canal passam só os avisos de quem entra e a conversa de antes da partida; o resto vai
em mensagem particular ao par. O lance é repetido até o `ACK`.

As regras estão em `irc.c`; a conexão muda com a versão:

| | Cartucho (`irc_cartucho.c`) | MSX-DOS (`irc_tcp.c`) |
|---|---|---|
| Quem fala IRC | o Pico, no firmware | o MSX |
| Conexão | SSL, porta 6697, com o certificado conferido | **sem cifra**, porta 6667 |
| Se cair | volta sozinho, com o mesmo apelido; a partida continua | a partida acaba |

Joga contra o PChess do MSXPi: o outro usa `ROOM` com a ligação TCP/IP, ou com o servidor MSXPi e
`PCHESSROOMS=irc`. O servidor MSXPi também volta à partida depois de uma queda; o original em UNAPI, não.

O SSL protege só o trecho até o servidor: ele vê os lances e a conversa, e outros usuários do IRC podem ver o
endereço de internet de quem joga.

## MSX-DOS (`fonte/unapi.c`)

Em MSX-DOS, `unapi.c` faz por software o papel das portas do cartucho, e `sala.c` não muda. No primeiro
uso a BIOS do SM-X reserva 30 bytes abaixo de `HIMEM`, onde fica o MSX-DOS 1; o jogo empresta a ela uma
área sua e desfaz a reserva ao sair.

## Ensaios (`testes/`)

- `simular.py`: jogadores com o código do jogo e o do firmware, ou com a UNAPI, numa rede que perde,
  repete e atrasa.
- `irc.py`: a sala pela internet, com um servidor IRC simulado. Com `--msxpi`, o adversário é também o código
  original do MSXPi, que não vem aqui.
- `openmsx.py`: dois MSX emulados, da sala ao mate, com a ROM ou com o `PCHESSU.COM` e a BIOS UNAPI do
  SM-X. A BIOS e os arquivos do MSX-DOS não vêm aqui; o começo do arquivo diz onde achar.
- `adversario_teste.py`: o adversário do PC, por UDP de verdade.

Em aparelhos reais, um MSX com o cartucho e um SM-X já se acharam e começaram uma partida na rede local, e a ROM e o
`PCHESSU.COM` jogaram pela internet contra o PC.

## Saves de outros jogos

O PChess não grava nada, mas o firmware guarda saves de só dois jogos e reserva o lugar ao ligar. Com
o PChess e mais um jogo, os saves do outro ficam; um terceiro jogo toma o lugar do mais antigo.

## Licença

O jogo é MIT, como o original (`LICENSE`): vale para o código, a ROM e o `PCHESSU.COM`.

O `yamanooto-pchess.uf2` leva também, sob os termos dos donos:

- o firmware `yamanooto-rede`, modificado a partir do PicoVerse de cristianoag, licença
  [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/): sem uso comercial. O código está no ramo
  [`yamanooto-rede`](https://github.com/djogopatrao/msx-picoverse-public/tree/yamanooto-rede);
- a BIOS do FM-PAC, da Panasonic, que vem no repositório do PicoVerse.
