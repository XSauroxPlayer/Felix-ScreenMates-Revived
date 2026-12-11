# Felix ScreenMates Revived

*[English](README.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

**The Felix ScreenMates** (AdTools, 1999), il gatto del desktop, su Windows 10 e 11: niente installazione, niente
riquadri di schermo vecchio trascinati in giro, più grande sugli schermi ad alta risoluzione, e nulla scritto in
Windows.

![Felix a 2x, fotogrammi disegnati dalla DLL in un test](docs/screenshot.png)

## Gioca

1. Scarica `Felix-ScreenMates-Revived.zip` dalle [release](../../releases) e scompattalo dove vuoi.
2. Avvia `BRISCOLA.EXE` (il nome che il programma aveva sul disco).

Felix spunta dal bordo inferiore dello schermo, poi cammina sulla barra delle applicazioni e sulle barre del titolo
delle finestre, si siede, gioca e guarda la TV. Lo si trascina con il mouse; con il tasto destro su di lui si apre
il menu (Stand Still, About, Exit). Exit mostra un'immagine di saluto: cliccala o chiudila.

## Cosa sistema

Il `BRISCOLA.EXE` originale, non modificato, carica dalla sua cartella il nostro `winmm.dll`, che:

- disegna Felix in finestre trasparenti pixel per pixel: l'originale copiava nella sua finestra lo schermo sotto di
  lui, e da Windows Vista in poi questo lascia riquadri di schermo vecchio e scie attorno al gatto;
- lo ingrandisce sugli schermi grandi (il gioco vede uno schermo più piccolo e l'immagine viene scalata), a pixel
  netti o sfumati, e rende il programma consapevole dei DPI, così Windows non lo sfoca;
- lo tiene sulle barre del titolo che ci sono davvero (non su finestre nascoste o "cloaked", non sui bordi
  invisibili);
- toglie "Run on Startup", che copiava il programma in `C:\Program Files`, scriveva nel registro e creava un
  collegamento nel menu Start, e rifiuta qualunque scrittura del genere; il suo file ini resta nella cartella del
  programma invece che in `C:\Windows` (VirtualStore);
- centra la finestra About, che ora si chiude anche con Esc o con la X, e ingrandisce l'immagine di saluto.

Per avviare Felix con Windows, metti un collegamento a `BRISCOLA.EXE` nella cartella Esecuzione automatica
(Win+R, `shell:startup`).

## Impostazioni

`FelixScreenMates.ini`, sezione `[Display]`:

| Chiave | Valori |
| --- | --- |
| `Scale` | `auto` (predefinito: grande come su uno schermo 1024x768 del 1999; 1.5 a 1080p, 2 a 1440p, 3 a 2160p), oppure da `1` a `8` |
| `Filter` | `auto` (predefinito: pixel netti per i numeri interi, sfumati altrimenti), `nearest`, `smooth` |

Sezione `[Debug]`: con `LogLevel=0` non viene scritto `felix_log.txt`; il log dice cosa è successo se qualcosa non va.

## Compilazione

Servono Visual Studio 2022 (C++), Python 3, 7-Zip e il `BRISCOLA.EXE` originale (307.200 byte, PE time stamp
0x37bd8616) nella cartella del repository.

```
build.bat                                   :: wrapper\build\Release\winmm.dll e deskrun.exe
python tools\build.py                       :: cartella di gioco game\
powershell -File tools\make_dist.ps1        :: dist\Felix-ScreenMates-Revived.zip
```

`tools/gen_winmm_proxy.py` genera gli stub che passano le altre funzioni di winmm alla DLL di sistema. `NOTES.md`
contiene l'analisi (Ghidra) e i dettagli.

## Test

`tools/run_test.ps1` avvia il programma su un desktop nascosto tutto suo (`deskrun.exe`), quindi sullo schermo non
compare nulla e il mouse non viene toccato; la DLL scrive i fotogrammi di ciò che l'utente vedrebbe
(`FELIX_SHOTS`), clic e comandi di menu vengono inviati come messaggi alle sue finestre:

```
powershell -File tools\run_test.ps1 -Seconds 30 -ShotsEvery 1000 -Window "800 600 1400 500" -Actions "10:rclick CHsmate;12:key DTpopmenu 27"
python tools\contact.py game\shots scratch\contact.png
```

## Licenza

Il codice di questo repository è sotto licenza MIT (vedi `LICENSE`).
The Felix ScreenMates e i suoi dati appartengono ai rispettivi titolari dei diritti. Felix è un marchio del suo
proprietario.

## Supporto

Questo progetto è gratuito. Se ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/xsauroxplayer).
