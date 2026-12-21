# Resona-ITG-BombDrop (`v0.1.0`)

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG BOMBDROP Cover" width="200" />
  <img src="box/images/screen.png" alt="ITG-BombDrop Box App" width="372" />
</p>

48 kHz polyphonic WSOLA Drop + **-24 semitone Dive Bomb** **DSP Sound Module** (`dsp/`, `org.itg.bombdrop-dsp`) and dedicated **Resona Box App** (`box/`, `org.itg.bombdrop-box`) for the **LIVTRA Resona Box**.

Combines an 8-step polyphonic `TIGHT`-engine Drop shifter (`-1` .. `-7`, `OCT (-12)`) with a virtual-pedal `-24 semitone` Dive Bomb (reaching down to `-36 st` at `OCT`), clickless 4 ms zero-latency pure dry bypass idle with continuously warmed history rings, 12-segment vertical dive meter, and 5 rotary `TOE-HEEL` sweep presets (`100ms-100ms` to `1600ms-1200ms`).

---

## Repository Structure

```text
Resona-ITG-BombDrop/
├── dsp/       # Sound Module (org.itg.bombdrop-dsp v0.1.0)
├── box/       # Companion Box App (org.itg.bombdrop-box v0.1.0)
└── LICENSE    # GNU General Public License v3.0
```

- **DSP Sound Module (`dsp/`)**: See [`dsp/README.md`](dsp/README.md) for architecture details and standalone module parameters (`DROP`, `DROP STEP`, `DIVE`).
- **Box App (`box/`)**: See [`box/README.md`](box/README.md) for dual-knob controls (`MOMENT` ↔ `TOGGLE`, `TOE-HEEL` rotary presets) and MIDI control (`CC #80`, `CC #81`, `CC #68`, `PC #0..7`).

---

## Building from Source

Requires **LIVTRA Creator Lab (`resona-lab`)** with SDK Platform API 1 (`RBX1` target):

```powershell
# 1. Verify & build DSP Sound Module (.rpk)
cd dsp
resona-lab check .
resona-lab pack build .

# 2. Build Companion Box App (.rpk)
cd ..\box
resona-lab app build .
```

Install `org-itg-bombdrop-dsp.rpk` onto your Resona Box alongside `org-itg-bombdrop-box.rpk` (or `ITG SUITE` `v0.1.2+`, which integrates `BOMBDROP` in Slot 7).

---

## License

Licensed under the **GNU General Public License v3.0 (GPL-3.0-or-later)**. See [`LICENSE`](LICENSE).
Built against the [Resona SDK](https://github.com/LIVTRA-Audio/resona-sdk) (GPL-3.0).