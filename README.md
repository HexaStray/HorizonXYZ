<p align="center"><img src="icon.svg" width="128" alt=""></p>
<h1 align="center">HorizonXYZ</h1>
<p align="center">A chess engine that learned the game by playing itself.<br><a href="https://trickystray.whiskersvrreal.workers.dev"><b>Play it in your browser</b></a></p>

## Download

| | |
|---|---|
| **Windows** | [Most PCs](downloads/HorizonXYZ-1.0-windows-avx2.zip), [older PCs](downloads/HorizonXYZ-1.0-windows.zip) |
| **Mac** | [Apple chip](downloads/HorizonXYZ-1.0-mac-apple-silicon.zip), [Intel chip](downloads/HorizonXYZ-1.0-mac-intel.zip) |
| **Linux** | [Most PCs](downloads/HorizonXYZ-1.0-linux-avx2.zip), [older PCs](downloads/HorizonXYZ-1.0-linux.zip) |
| **Browser** | [Web worker](downloads/HorizonXYZ-1.0-browser.zip) |

Click one, then press the download button on the right. Unzip it and add the file to a chess program that speaks UCI, such as [Cute Chess](https://cutechess.com) or [En Croissant](https://encroissant.org). HorizonXYZ has no board of its own.

Your computer may warn you about it, because the files aren't signed.

## Settings

| Setting | What it does |
|---|---|
| `Hash` | Memory for remembering positions, in MB. More helps in long games. |
| `UCI_LimitStrength` and `UCI_Elo` | Makes it weaker, from 500 to 2900. |
| `UCI_Chess960` | For Chess960. |
| `EvalFile` | Loads another net, if you trained one. |

## How strong is it?

About 2850. That comes from short matches against Stockfish 19 at its own rated levels, with a fifth of a second a move, so take it as a rough number. The lower settings were matched the same way down to 1500. Below that they were only matched against each other.

## How it works

The search is alpha-beta with the usual friends: a hash table, null moves, late move reductions, singular extensions and a good memory for which moves worked before.

The evaluation is a small neural net, 768 inputs to two sets of 128 and then one number. It never saw a human game or another engine. The first training games were played knowing only what the pieces are worth. The net learned from those, played the next round, and learned from that. In all it was 10 million positions.

| Folder | What's in it |
|---|---|
| `src` | The engine |
| `train` | The trainer that made the net |
| `web` | The wrapper for browsers |
| `downloads` | Ready to run |
| `index.html` | The download page |

## Build it yourself

You need [zig](https://ziglang.org), or `pip install ziglang`.

    ./build.sh

`./build.sh all` makes every download. `build/horizonxyz bench` checks the speed.

## Using it

Download it, play it, enter it in tournaments and read the code. Ask first if you want to put it, or parts of it, in something of your own. The details are in [LICENSE](LICENSE).

The download page uses Bricolage Grotesque and Figtree, which have their own licences in `fonts`.
