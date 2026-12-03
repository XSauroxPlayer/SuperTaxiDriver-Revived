# Super Taxi Driver Revived

*[Read in English](README.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![In guida a 3440x1440, 21:9](docs/screenshot.png)

**Super Taxi Driver** (1999) su Windows 10 e 11, in italiano, inglese, spagnolo, francese, tedesco o olandese.
Il gioco è stato scritto per DirectDraw, Direct3D 5 e Direct3D Retained Mode su Windows 95/98. Il Retained Mode
(`d3drm.dll`) non c'è più nei Windows attuali, e con il DirectDraw di sistema il gioco si blocca prima di aprire la
finestra. Questo progetto gli dà un nuovo `ddraw.dll` e un nuovo `d3drm.dll`, scritti da zero, che disegnano il 3D
del gioco con Direct3D 11 alla risoluzione del monitor.

L'eseguibile originale italiano del 1999 resta invariato. La correzione è fatta da due DLL accanto a lui, un piccolo
launcher e un file di impostazioni.

## Giocare

1. Scarica `SuperTaxiDriver-Revived.zip` dalla pagina [Releases](../../releases) ed estrailo.
2. Avvia `Super Taxi Driver\SuperTaxiDriver.exe` e scegli la lingua.

Non serve installare niente, montare immagini o avere il CD. Il gioco va in una finestra a schermo intero senza bordi,
alla grandezza del monitor. Tasti e joystick si impostano nel menu opzioni del gioco. Opzioni e punteggi restano
nella cartella `Data` del gioco.

## Cosa corregge

- **Grafica.** `ddraw.dll` implementa quello che il gioco usa di DirectDraw e Direct3D 5 su Direct3D 11, e
  `d3drm.dll` la parte di Direct3D Retained Mode che usa: frame, modelli dai file `.x`, luci, nebbia, texture.
  Resta un renderer software di riserva.
- **Alta risoluzione.** Il 3D viene disegnato alla grandezza che ha sullo schermo. Il gioco rileggeva l'immagine
  dalla scheda video più volte per fotogramma (per trovare i colori e per sfumare il cruscotto): ora quei passaggi
  li fa la scheda video.
- **Schermi larghi.** Sui monitor 16:9 e 21:9 il 3D riempie tutta la larghezza; menu e cruscotto restano nel 4:3
  centrale.
- **Distanza di visuale.** La città viene disegnata tre volte più lontano dell'originale, e la nebbia si sposta con
  lei.
- **Musica.** Le tracce audio del CD suonano da `music\trackNN.ogg`; i comandi CD del gioco e il volume sono emulati.
- **Voci.** Il gioco lasciava bloccati i suoi buffer audio, e sui Windows attuali suonavano silenzio.
- **Lingue.** Il gioco italiano del 1999 prende testi, voci e immagini con scritte dall'edizione europea del 2000
  (inglese, spagnolo, francese, tedesco, olandese). Quell'edizione ha le texture a metà risoluzione, quindi la sua
  grafica non viene usata. Le lettere accentate dei font spagnolo e francese si vedono giuste, e il tasto del "sì"
  nelle domande del gioco segue la lingua (O in francese, J in tedesco e olandese).
- **La finestra.** All'avvio viene in primo piano con il fuoco della tastiera.

Il gioco va a 20 fotogrammi al secondo, come ha sempre fatto: la sua logica è legata a quella velocità.

## Impostazioni

`SuperTaxiRevived.ini`, accanto al gioco:

| Sezione | Chiave | Valori (il primo è quello di default) | Effetto |
| --- | --- | --- | --- |
| `[game]` | `language` | `it`, `en`, `es`, `fr`, `de`, `nl` | la lingua (la imposta il launcher) |
| `[launcher]` | `ask` | `1`, `0` | 0 = il launcher avvia il gioco senza chiedere (la casella "non chiedere più" lo imposta) |
| `[display]` | `mode` | `fullscreen`, `window` | fullscreen è una finestra senza bordi grande quanto il monitor |
| `[display]` | `topmost` | `1`, `0` | tiene la finestra del gioco sopra le altre |
| `[display]` | `filter` | `sharp`, `smooth` | ingrandimento dell'immagine 2D (menu, cruscotto) |
| `[display]` | `integer_scale` | `0`, `1` | ingrandisce l'immagine 2D solo di numeri interi |
| `[display]` | `render_scale` | `0`, `1`..`8` | risoluzione 3D: 0 = la più alta che lo schermo permette, 1 = 640x480, n = n volte |
| `[display]` | `renderer` | `gpu`, `cpu` | Direct3D 11, o il renderer software se la scheda video dà problemi |
| `[display]` | `fill_cracks` | `1`, `0` | chiude le fessure sottili tra i poligoni che si vedono ad alta risoluzione |
| `[display]` | `max_fps` | `60`, `0`, *n* | massimo di fotogrammi mostrati al secondo (0 = la frequenza del monitor) |
| `[display]` | `shading` | `original`, `smooth` | facce in tinta unita come nel 1999, o luce sfumata tra le facce |
| `[display]` | `widescreen` | `1`, `0` | 3D su tutta la larghezza degli schermi larghi, o 4:3 con le bande nere |
| `[display]` | `draw_distance` | `3`, `1`..`10` | quanto lontano viene disegnata la città, in volte l'originale |
| `[audio]` | `music_volume` | `100`, `0`..`100` | volume della musica in percentuale (si somma all'impostazione del gioco) |
| `[mouse]` | `capture` | `auto`, `on`, `off` | tiene il cursore nel gioco (auto = solo a schermo intero) |
| `[debug]` | `log` | `1`, `0`, `2` | `ddraw_log.txt`: 0 niente, 1 i problemi, 2 tutto |

`SuperTaxiDriver.exe [--lang it|en|es|fr|de|nl] [--ask] [argomenti del gioco...]`: `--lang` avvia una lingua senza
la finestra, `--ask` mostra la finestra anche con `ask=0`. Gli altri argomenti vanno al gioco.

## Compilare

Servono Python 3 con Pillow, 7-Zip, ffmpeg (nel `PATH`) e Visual Studio 2022 con C++. I dischi non sono in questo
repository: i loro zip vanno in `source\` (i nomi sono in `tools\build.py`): il CD italiano del 1999 (il gioco e la
musica) e la riedizione europea del 2000 (le lingue).

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
```

Esegue `build.bat` (le due DLL e il launcher) e `tools\build.py` (la cartella del gioco, estratta direttamente dai
dischi: i file del gioco, la musica in Ogg Vorbis, `lang\<codice>\` per ogni lingua), poi scrive
`dist\Super Taxi Driver\` e `dist\SuperTaxiDriver-Revived.zip`. `python tools\build.py` da solo crea `game\` per lo
sviluppo; `build.bat` poi ci copia le DLL.

| Percorso | Contenuto |
| --- | --- |
| `wrapper\src\` | i sorgenti di `ddraw.dll` (C): DirectDraw, Direct3D, i renderer GPU e software |
| `wrapper\src\rm\` | Direct3D Retained Mode; `d3drm_fwd.c` è `d3drm.dll`, che inoltra a `ddraw.dll` |
| `wrapper\src\game.c`, `lang.c` | le modifiche al gioco, e le lingue |
| `wrapper\src\cdaudio.c`, `dsound_fix.c` | la musica del CD, e la correzione delle voci |
| `wrapper\SuperTaxiRevived.ini` | le impostazioni di default |
| `launcher\` | `SuperTaxiDriver.exe`, la scelta della lingua |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1` (prove automatiche), `is5cab.py` (cabinet InstallShield 5), `bin2iso.py`, `disasm.py`, `xdump.py` (lettore dei `.x` binari), `ghidra\` |
| `NOTES.md` | come funzionano il gioco e il port, e le scoperte dietro ogni correzione |

`wrapper\build\logger\Release\ddraw.dll` è una seconda DLL con lo stesso nome: un proxy diagnostico che registra ogni
chiamata DirectDraw / Direct3D e la passa al DirectDraw di sistema.

## Prove

`tools\run_test.ps1` avvia il gioco, manda tasti ai secondi indicati, lo chiude e stampa cosa è successo:

```
pwsh -File tools/run_test.ps1 -Seconds 60 -FrameShots 5 -Front -Keys "20:esc 25:enter 29:enter 33:enter 50:up*4000"
```

Le finestre di prova stanno in primo piano. Variabili d'ambiente lette da `ddraw.dll`:

| Variabile | Effetto |
| --- | --- |
| `STD_LOG_LEVEL=n` | livello del log, al posto di `[debug] log` |
| `STD_LOG=percorso` | file di log al posto di `ddraw_log.txt` |
| `STD_LANGUAGE=codice` | lingua, al posto di `[game] language` |
| `STD_DRAW_DISTANCE=n` | distanza di visuale, al posto di `[display] draw_distance` |
| `STD_BACKGROUND_INPUT=1` | tastiera anche quando la finestra non è in primo piano (la imposta `run_test.ps1`) |
| `STD_SHOTS=n` | salva il fotogramma mostrato ogni n secondi in `shots\` (BMP) |
| `STD_DUMP_FRAME=n` / `key` | scrive ogni disegno 3D del fotogramma n (o di quello dopo F12) in `dump_frame.txt` |
| `STD_FILL_DEBUG=1` | disegna in magenta il riempimento delle fessure |
| `STD_TEST_CLOSE_AT=s` | chiude la finestra del gioco dopo s secondi |
| `STD_PROFILE=s` | campiona il thread del gioco per 10 s dal secondo s e scrive nel log dove va il tempo |
| `STD_LIMIT=n` | con la DLL logger: registra ogni tipo di chiamata solo n volte (default 30) |

## Licenza

Il codice di questo repository è sotto [licenza MIT](LICENSE); `wrapper\src\third_party\stb_vorbis.c` è di pubblico
dominio (o MIT), di Sean Barrett. Super Taxi Driver e i suoi dati appartengono ai rispettivi titolari dei diritti.

## Supporto

Questo progetto è gratuito. Se ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/xsauroxplayer).
