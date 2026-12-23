# Fenmark

An original real-time strategy game in C++20 and SDL3. Rival holds share a flooding
fenland: gather, build, advance through three eras, and bring down every rival Moothall.

Every so often the tide rises. Flooded fen more than halves walking speed, so the fords
between holds open and close, and barley plots beside the fen yield 35% more food.

Every hold has a hill in reach. Blows from above do a quarter more harm and from below a
quarter less, whoever stands on a hill sees and shoots further, and climbing is slow. Only
walls can be built on a slope.

![A battle beside a brick-era hold](docs/screenshot.png)

## Build and play

Needs CMake 3.20+, a C++20 compiler and SDL3 (`brew install sdl3`).

    cmake -S . -B build
    cmake --build build -j
    ./build/fenmark

Skip the menu with `./build/fenmark --match 2 fierce 42` (rivals, skill, map seed) or
`./build/fenmark --chapter 3 steady` (campaign chapter, skill).
Press F1 in a match for the controls.

## Campaign

Six linked chapters follow Heron hold from the winter flood to the long tide: raise a hold,
lead stranded families across the fords, hold out against raids, burn the watchtowers, pay
the barge folk, and bring down two rivals while the tides stand twice as long. Winning a
chapter opens the next, and each can be played at any of the three skills. Chapters can be
saved and loaded like any match.

Chapters live in `src/sim/mission.cpp`: the table at the top holds their text, map and tide,
the constructor sets the stage, and `judge` holds the goals and events. Every chapter is
tested at every skill: a stand-in player must win it, and leaving it alone must lose it.

## Sharing it

`packaging/make-app.sh` builds `dist/Fenmark-1.4.zip`, a self-contained Mac app with a note on
how to open it. Raise `VERSION` in the script for each release; everyone in an online match
should have the same one.

- For an app that runs on macOS 11 and later, on Apple silicon and Intel, first unpack an SDL3
  source release and run `packaging/build-sdl.sh` on it. That fills `third_party/sdl3`, which is
  not in this repository. Without it, the script uses Homebrew's SDL, which needs a recent macOS
  on the same kind of Mac.
- Without an Apple Developer ID the app is only signed locally, so macOS asks people to approve
  it once. With one, set `SIGN_ID` and notarize the zip.
- `packaging/icon.cpp` draws the icon from the game's own art.

## Playing with others

Two to four people, each on their own computer, with computer players in any seats you like.
Choose **Play with others**, then **Host a match**. Others on the same network see it listed;
otherwise they type the host's address. Enter opens chat. Everyone needs the same version.

- The host uses TCP port 47623 (`--port N` to change it) and announces the match on UDP 47624.
  macOS may ask to allow local network access or incoming connections.
- Over the internet, the host must forward the TCP port on their router, or everyone can join
  the same VPN. Traffic is not encrypted and there is no password.
- If someone leaves, a computer takes over their hold. If the host leaves, each remaining
  player can play on alone. Online matches cannot be paused, sped up or saved.
- `fenmark --host --name Ann` and `fenmark --join 192.168.1.20 --name Bo` skip the menu.

How it works: the host puts everyone's orders into numbered turns, ten a second, and every
copy plays the same turns. Checksums are compared every five seconds, and a copy that has
drifted is sent the host's state. Every copy holds the whole match, so a modified copy could
see through the fog; play with people you trust.

## Saved games

Pause (P) to save into one of five slots or load a match. F5 quick saves and F8, pressed
twice, goes back to it; Cmd or Ctrl with S and L do the same. The game also autosaves every
three minutes of play and whenever you leave a match or quit. A loaded match starts paused.

Saves live in `~/Library/Application Support/Fenmark/` on macOS. Use `--saves DIR` to keep
them elsewhere. When a saved field is added or changed, update `src/sim/save.cpp` and raise
the versions in `src/app/saves.h`; older saves are then refused with a clear message.
Matches and chapters started before 1.4 have no hills and carry on without them. Saves with
hills need 1.4 or later; earlier versions say so.

## Layout

| Path | What it holds |
| --- | --- |
| `src/sim/defs.cpp` | Every unit, building and technology. Balance changes go here |
| `src/sim/world.*`, `path.cpp`, `mapgen.*` | Simulation: fixed 20 ticks a second, deterministic, no graphics |
| `src/sim/ai.*` | Computer player. Uses the same commands as you and gets no free resources, but knows where rival holds are |
| `src/sim/mission.*` | Campaign chapters: their ground, goals and events |
| `src/sim/save.*`, `archive.h` | Packs a whole match so it resumes exactly |
| `src/net/` | Sockets, finding matches, and keeping copies in step |
| `src/app/` | SDL3 front end. All art, sound and music is generated in code |
| `tests/sim_tests.cpp` | Headless tests, including full computer-only matches |

## Test

    ctest --test-dir build -j 4 --output-on-failure

`./build/fentests watch 7 3 30` prints how a computer-only match unfolds (seed, players,
minutes). `./build/fenmark --script FILE` drives the real interface from a text file:
`click x y`, `rclick x y`, `drag x1 y1 x2 y2`, `key NAME`, `wait FRAMES`, `forward TICKS`,
`shot FILE.png`, `print`. The full list is in `src/app/main.cpp`.

## License

[MIT](LICENSE). The packaged app also contains SDL3, which has its own zlib license.
