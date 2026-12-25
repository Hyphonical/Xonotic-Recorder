# Xonotic movement recorder

A recorder mod for the DarkPlaces engine (the engine behind Xonotic) that
logs movement telemetry while you play. The recordings are used offline to
train a movement prediction model. Everything stays on your machine until
you choose to send files.

## Quick start (Linux)

1. Clone DarkPlaces next to this folder:

   ```
   git clone https://gitlab.com/xonotic/darkplaces.git
   ```

2. Copy the recorder overlay into your DarkPlaces checkout:

   ```
   make install
   ```

   This expects the checkout at `../darkplaces`. Point elsewhere with
   `make install DARKPLACES=/path/to/darkplaces`.

3. Build as usual (the usual DarkPlaces Linux build dependencies apply):

   ```
   make build
   ```

   That runs `make sdl-release` inside your DarkPlaces checkout.

4. Run the built binary from your Xonotic folder, so it finds the usual
   game data, and enable the recorder in the console:

   ```
   cl_rec 1
   ```

   Or add it to the launch parameters as `+cl_rec 1`.

5. Play. One `.log` file per map session appears in the `recordings`
   folder of your Xonotic user directory (on Linux typically
   `~/.xonotic/data/recordings/`).

6. Compress and send the recordings when you are done:

   ```
   make compress ARGS="--dir /path/to/recordings"
   ```

   Plain uncompressed `.log` files are fine too. Compression only makes
   uploading smaller and faster.

## What gets recorded

At 60 moments per second: your position, velocity, view direction,
movement keys, health, grounded/crouched/slick/water state, a raycast scan
of the surroundings (25 directions by 11 heights, with distances and
surface information), the direction and distance to the current
checkpoint or goal, and race events (start, checkpoint, finish, death,
restart, teleports, time gaps).

Each file starts with a small header: map name, start timestamp, recorder
settings, and the physics cvars in effect (speeds, acceleration, gravity,
jump velocity), so recordings made under different settings never get
mixed up.

Privacy, in short:

- Files are written only to your own disk. Nothing uploads itself.
- Logs contain gameplay numbers only. No chat, no player names, no IP
  addresses, no account data.
- You choose what to send, and to whom.

## Storage cost

Measured on real recordings: about 15 MB per minute uncompressed, or
about 1.2 MB per minute after gzip compression (roughly 70 MB for a full
hour). Short sessions on a few maps are a few tens of MB compressed.

Compressing needs only Python 3.8 or newer (gzip is in the standard
library). Plain `.log` files are fine to send too.

## Recording good data

- Prefer natural movement maps, without weapons or gimmicks. Weapon
  use is not recorded, so maps built around shooting teach nothing extra.
- Variety beats volume: many different maps teach more than grinding one
  map for hours. Mix up the style, building theme, and movement style
  from map to map.
- 20 attempts or more per map is plenty.
- Play real full runs toward the goal.
- If you fall or get stuck, respawn quickly and go again. Short failed
  attempts are filtered out automatically later.
- Clean, serious attempts are worth more than playful wandering.

## Recorder cvars

- `cl_rec` (0/1, default 0): turn recording on or off.
- `cl_rec_debug` (0/1, default 0): draw the scanner rays and goal
  direction on screen while playing. Handy for seeing what the recorder
  sees, at a small framerate cost.

## Troubleshooting

- `skipped, written in the last minute`: the file was still being written.
  Wait a minute and run the compressor again.
- `skipped, an archive with this name exists`: that recording was already
  compressed.
- The compressor prints `not a directory`: the `--dir` path is wrong. Use
  `--dir` with the folder your recordings actually landed in.

## Files in this repo

- `darkplaces/`: the overlay. Copy these files over a clean DarkPlaces
  checkout (or use `make install`). Three stock files are replaced with
  recorder-aware versions (`cl_main.c`, `gl_rmain.c`, `makefile.inc`), the
  dispatcher lives at the root (`mods.c`, `mods.h`), and the recorder
  itself is the six files in `bot/`.
- `Makefile`: Linux helper targets for installing, building, and
  compressing.
- `compress.py`: standalone gzip compressor for `.log` recordings.

DarkPlaces is GPL licensed; see `COPYING` in your DarkPlaces checkout. The
recorder files in this repo are additions to that engine and are shared
under the same terms.
