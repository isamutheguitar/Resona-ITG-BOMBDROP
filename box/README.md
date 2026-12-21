# ITG-BombDrop

<p align="left">
  <img src="images/cover.jpg" alt="ITG BOMBDROP Cover" width="180" />
  <img src="images/screen.png" alt="ITG-BombDrop Box App" width="334" />
</p>

Dedicated **Box App** for LIVTRA RESONA BOX pairing with **`ITG BOMBDROP DSP`** (`org.itg.bombdrop-dsp` v0.1.0). Combines an 8-step polyphonic WSOLA Drop shifter with a PitchBender-inspired virtual-pedal **-24 semitone Dive Bomb** (down to `-36` semitones at `OCT`).

- **App ID**: `org.itg.bombdrop-box`
- **DSP Pack ID**: `org.itg.bombdrop-dsp` (`0.1.0`)

## Controls
- **Upper Knob (SELECTOR) Turn**: Select base Drop step (`-1` .. `-7`, `OCT`)
- **Upper Knob (SELECTOR) Short Push**: Toggle Drop pitch shifter `ON` / `OFF` (at `OFF` + dive `0`, outputs zero-latency pure bypass while warming history buffers)
- **Upper Knob (SELECTOR) Long Push (~550 ms)**: Switch dive trigger mode (`MOMENT` ↔ `TOGGLE`)
- **Lower Knob (CUSTOMIZE) Turn**: Rotary select `TOE-HEEL` dive preset (`100ms-100ms`, `300ms-100ms`, `800ms-300ms`, `1600ms-600ms`, `1600ms-1200ms`)
- **Lower Knob (CUSTOMIZE) Push**: Execute Dive Bomb (`0 → -24` when Drop `OFF`, or `base → base - 24` when Drop `ON`)

## MIDI
- `CC #80`: Drop `ON` (`>= 64`) / `OFF` (`<= 63`)
- `CC #81`: Base Drop step (`-1` .. `OCT`)
- `CC #68`: Direct Expression / Dive Bomb depth (`0..127`)
- `PC #0..7`: Instant base Drop step recall
