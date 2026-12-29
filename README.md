# Charades for Q2 Pod

A party guessing game for the Shanling Q2 with [Q2 Pod](https://github.com/DiamondBond/q2-pod). Hold the Q2 to your forehead, let your friends describe or act out the word, and get as many as you can before time runs out. 84 decks, 4,016 words, no network, about 280 KB to download.

## Screenshots

The game's own renderer at 375 × 320.

<p align="center">
  <img src="docs/screenshots/home.png" width="240" alt="Home">
  <img src="docs/screenshots/decks.png" width="240" alt="Deck list">
  <img src="docs/screenshots/ready.png" width="240" alt="Ready to start">
  <img src="docs/screenshots/play.png" width="240" alt="A word in play">
  <img src="docs/screenshots/correct.png" width="240" alt="Correct answer">
  <img src="docs/screenshots/results.png" width="240" alt="Results">
  <img src="docs/screenshots/mix.png" width="240" alt="Choosing decks for a mix">
  <img src="docs/screenshots/winner.png" width="240" alt="Team scores">
  <img src="docs/screenshots/decks-light.png" width="240" alt="Light mode">
</p>

## Play

- **Play**: pick a deck and go. The best score is kept for each deck and round time.
- **Teams**: 2 to 4 teams, 1 to 5 rounds, a scoreboard after every turn.
- **Mixes**: Everything, Family Mix, Surprise Me (another deck each turn), and My Mix, which you build by holding Centre on decks.
- Words don't come back until their deck has been played through, even after a restart.
- After each round you can fix a wrong call: select the word and press Centre.

The Q2 has no motion sensor, so there is no tilting. These controls work without looking:

| Control | During a round | Elsewhere |
| --- | --- | --- |
| Centre | Got it | Choose; hold on a deck to add it to My Mix |
| Wheel, a firm third of a turn | Pass | Move the selection, faster on a long spin |
| Tap the right or left half | Got it, or pass | Tap to choose, drag to scroll |
| Return | Pause | Back |
| Hold Return | Close the app | Close the app |

Your music keeps playing, and Play/Pause and the side buttons still control it. The game's own sound is the Q2's buzzer, clicking through the case: the countdown, one click for a pass, two for a correct answer, each of the last five seconds, and a rattle when time is up. It works alongside music and with headphones in. Turn it off in Settings.

**Settings**: round time (30 seconds to 3 minutes, or no limit), clues (say anything, or act only), whether a pass costs a point, golden cards worth two, screen taps, the buzzer, and a reset for played words. Light and dark, and Wheel Sensitivity in menus, follow Q2 Pod.

## Your own decks

Put UTF-8 text files in `userdata/decks/` in the app's folder on the card (`.charade/`, or `.q2/apps/charade/` if Q2 Pod installed it there). One word or phrase a line:

```text
# Family Jokes
Grandpa's Driving
Bà Ngoại
The Camping Trip
```

They appear under **Your Decks** the next time the game opens. Up to 24 decks and 3,000 words. Letters cover Western and Central European languages and Vietnamese. Updates leave this folder alone; removing the app deletes it.

## Install

Extract `q2-charade.zip` from the [latest release](https://github.com/lampsonlnguyen/q2-charade/releases/latest) to the root of the SD card, so it holds `.charade/q2app`, then open **Library → Games → Charades**.

## Root access

Only root may open the buzzer (`/dev/mcu`), so `q2app` says `root=1`. The program opens the screen and the buzzer, then becomes Q2 Pod's ordinary app user for good, before it reads a file, takes input or does anything else. The buzzer is handed to a small helper process (the same program, started as `q2-charade buzzer`) that holds nothing else and ends with the game. The game changes nothing outside its own folder and never uses the network. Without root it plays the same, silently.

## Build

Needs clang, lld, make, Python 3 and zip. No sysroot: the program is freestanding.

```sh
make            # dist/q2-charade.zip
make check      # rules, controls and every screen, on your computer
python3 tests/run_mips.py dist/.charade   # the Q2 program on an emulated CPU (pip install unicorn)
```

- `decks/decks.txt`: the words. Edit it and run `make`; a duplicate or overlong word is an error.
- `src/app.c`: rules and controls. `src/draw.c`: the screens. `src/platform_q2.c`: the Q2 itself.
- `gen/`: letters and pictures, drawn by `tools/gen_art.py` and committed.

Every push is tested and built by GitHub Actions. To publish a release, change `VERSION` (and `docs/release-notes.md`) on `main`.

## Credits

The words were written for this game. Ideas came from open-source charades games, with no code or words taken: [Speechless](https://github.com/omer182/Speechless) (unplayed cards first, reviewing a turn, golden cards) and [Charades!](https://github.com/Jon-Salmon/charades) (plain word-list decks). Startup code is from [Buddy](https://github.com/DiamondBond/q2-fidget); letters are Baloo 2 and pictures Noto Color Emoji. See [LICENSE.txt](LICENSE.txt).
