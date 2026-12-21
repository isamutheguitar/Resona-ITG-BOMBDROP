# ITG BOMBDROP DSP

<p align="left">
  <img src="images/cover.jpg" alt="ITG BOMBDROP Cover" width="180" />
  <img src="images/screen.png" alt="ITG BOMBDROP DSP screen" width="334" />
</p>

48 kHz polyphonic WSOLA Drop + **-24 semitone Dive Bomb** DSP module for LIVTRA RESONA BOX (`org.itg.bombdrop-dsp`).

- **Base Drop Steps**: `-1`, `-2`, `-3`, `-4`, `-5`, `-6`, `-7`, `OCT (-12)`
- **Dive Range**: Additional `0 .. -24` semitones below active base drop (down to `-36` semitones on `OCT`, or `0 .. -24` when `DROP` is `OFF`).
- **Bypass Architecture**: When `DROP = OFF` and `DIVE = 0`, output transitions cleanly via 4 ms crossfade into zero-latency pure dry bypass while keeping internal 8192-sample / 1024-tap history rings continuously warmed for clickless, attack-ready dive engagement.
- **Fixed Voicing**: `CLARITY = 50%`, `ATTACK = 50%`.
- **Companion Box App**: `ITG-BombDrop` (`org.itg.bombdrop-box`).
