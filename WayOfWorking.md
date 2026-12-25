# Way of Working

## Original-game reference

Use [dcostap/aoe1-decomp](https://github.com/dcostap/aoe1-decomp) as the rules reference and behavior tie-out for any gameplay, UI, economy, combat, AI, or data-driven change.

- Local checkout, when present: `/Users/nickpappas/Downloads/aoe1-decomp`, or `$AOE_DECOMP`.
- Read the matching decomp source before implementing or changing a mechanic. Prefer recovered behavior over guesses from this remake.
- After the change, tie the result out against that source: costs, times, stance, states, ranges, and visible outcomes.
- The decomp targets the July 1998 Rise of Rome beta. This remake may run base-game data. Note any data difference instead of silently copying expansion-only values.
- Do not replace this native remake with the decomp. The decomp is the oracle, not the codebase to extend.

## Visual evidence

Use the retail [Age of Empires screenshots on MobyGames](https://www.mobygames.com/game/384/age-of-empires/screenshots/) as visual evidence of how the original looks.

- The decomp remains the rules and behavior tie-out. Screenshots do not override costs, times, or rules.
- When a change affects the HUD, buildings, units, construction, or the map view, compare the playtest screenshot with a matching original shot.
- Prefer the retail Windows and Macintosh galleries over the [demo gallery](https://www.mobygames.com/game/59333/age-of-empires-demo-version/screenshots/), which is a pre-release build.

## Playtesting

Agent playtests must not move the cursor, raise the game window, or take keyboard focus.

- Build with `./build.sh`.
- Drive the game with `./playtest.sh`. It starts a hidden window and talks to the game through files.
- Playtests mute audio. Do not play music or sound effects during a hidden run.
- Each run gets its own directory. The latest run is `build/playtest-latest`.
- `playtest.sh` stops on the first `error` ack. Prefix a command with `expect` when rejection is the intended result.
- After a build, smoke with a short `./playtest.sh` script, repro the changed mechanic only, and use `./sandbox.sh` as the full gate.
- `watch` ends when the local units stop moving. `waitdone` fails fast if local work stalls.
- Screenshots are written as PPM and converted to PNG in the run directory. Compare visual changes with the retail MobyGames shots.
- Do not use computer-use, `osascript` activation, `screencapture`, or synthetic desktop clicks for playtests.
- A visible `./run.sh` session is only for the user to play.
