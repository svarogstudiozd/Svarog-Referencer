<img src="assets/Screenshot-7.png" />

### Svarog Referencer +

A mixing and mastering reference tool for macOS and Windows. Load reference tracks, A/B them against your mix, and use the built-in filters, LUFS meter and spectrum analyser to hear what you need to hear. Includes a built-in session timer so you can keep track of how long you've been working.

Built/vibe coded with JUCE as a personal project. Shared because it might be useful to someone else.

| | |
|---|---|
| **Status** | v0.1.1 — early, unsigned |
| **Formats** | AU, VST3 (macOS) · VST3 (Windows) |
| **Tested with** | Logic Pro, Cubase, Luna (macOS) · Reaper (Windows) |

---

## What it does

- Load up to **8 reference tracks** and switch between them instantly.
- **Follow mode** — keeps the reference in sync with your DAW's transport, with an adjustable offset. Free-run or loop a section instead.
- **Multiple loop regions per reference** — shift-drag on the waveform to add regions anywhere. Click a region to make it active, drag its edges to resize, click its `×` to delete. The Loop button toggles looping globally; when off, regions turn grey and clicks on them just seek. Shift+drag always creates a region and auto-enables Loop.
- **Filter** — solo the low, mid or high band to compare frequency ranges between your mix and the reference.
- **LUFS meter** — short-term, momentary and integrated, for level-matched comparisons.
- **Match** — measures the DAW's loudness and adjusts the reference's gain to match it.
- **Spectrum analyser** — DAW trace and Reference trace drawn on top of each other, with delta mode, graph visibility toggles, a cursor tooltip, peak values on hold, and analyser quality selection.
- **Mono / Sides / Swap L/R** — Mono folds to the mid channel (`L = R = M`), Sides solos the side channel (`L = +S, R = −S`), Swap L/R flips the channels. Mono and Sides are mutually exclusive: pressing one disengages the other. When Sides is active the analyser reads the side signal, so the spectrum shows the side content rather than a mono-summed silence.
- **Project Tracking** — built-in session timer with auto-pause. Counts your session time and your total time across the project, pausing when you step away and resuming when audio returns.

---

## What's new in this version

This is an upgraded version of the original Svarog Referencer. The core workflow is the same, but the plugin has had a significant pass:

- **Redesigned interface** — every panel, well and control rebuilt with a consistent depth model (raised panels, recessed wells, gradient borders and highlights). The UI now reads as a single coherent instrument rather than a collection of separate widgets.
- **Resizable and flexible UI.**
- **BIG update on the spectrum analyser, ruler labels, waveform borders and button states.** Smoother (60 fps) animation and more detailed curves. Expand button to enlarge the graph. Delta button to show only the difference between DAW and Reference. Toggle each graph off individually (DAW, Reference, or both). Cursor tooltip showing the hovered frequency, with peak values on hold. Quality selector (`Q:`) for minimum / medium / maximum detail.
- **New Project Tracking section** — a session timer at the bottom of the plugin with Start / Stop / Waiting / Continue states and configurable auto-pause. Useful for tracking how much time you actually spend on a mix.
- **Slot tiles** — each reference slot is its own tile with a live status (loaded, loading, missing file), an accent indicator and a per-slot delete.
- **Smoother match and follow logic**, including improved auto-pause behaviour tied to audio activity.
- **Sides button** — solos the side (L − R) channel for both the DAW and the Reference, with an analyser tap that shows the side content in the spectrum. Mono and Sides are mutually exclusive.
- **Multiple loop regions** — shift-drag on the waveform to add loop regions anywhere in the track. Click to select, drag edges to resize, click `×` to delete. The Loop button toggles looping globally; when off, regions are greyed out and clicks on them just seek.
- **Loop button moved** next to the Loop In / Loop Out readout so the button and the values it controls sit side by side.
- **Filter bar order** now reads `Low | Mid | High | Low/Mid | Mid/High | Mono | Sides | Swap L/R`.

---

## Installation

### macOS

1. Download the latest macOS `.pkg` from the **Releases** page.
2. Double-click the `.pkg` and follow the installer.
3. macOS will warn you that the package is from an unidentified developer. Open **System Settings → Privacy & Security**, find the message about `Svarog Referencer +.pkg`, and click **Open Anyway**.
4. Run the installer to completion. It will place the AU and VST3 in the correct system folders.
5. If macOS blocks the plugin with a *"cannot be opened"* message, run the following in Terminal:

```bash
sudo xattr -cr "/Library/Audio/Plug-Ins/Components/Svarog Referencer +.component"
sudo xattr -cr "/Library/Audio/Plug-Ins/VST3/Svarog Referencer +.vst3"
```

6. Restart your DAW.

**Uninstall (macOS):**

```bash
sudo rm -rf "/Library/Audio/Plug-Ins/Components/Svarog Referencer +.component"
sudo rm -rf "/Library/Audio/Plug-Ins/VST3/Svarog Referencer +.vst3"
```

### Windows

1. Download the latest Windows `.zip` from the **Releases** page and unzip it.
2. Copy `Svarog Referencer +.vst3` to:

```
C:\Program Files\Common Files\VST3
```

3. Windows might ask for administrator permission. Click **Continue**.
4. If the plugin doesn't appear in your DAW, unblock it: right-click `Svarog Referencer +.vst3` → **Properties** → tick **Unblock** at the bottom of the **General** tab → **OK**.
5. Open your DAW and rescan plugins (usually in plugin preferences or settings).

---

## Basic usage

1. Insert **Svarog Referencer +** on your Stereo Out / Monitoring output.
2. Click **+ Add** to add a reference slot, then load an audio file into it.
3. Play your DAW. Use the **DAW / Reference** toggle at the top right to switch between your mix and the reference.
4. Use **Match** to level-match the reference to your mix, or **Follow** to keep the reference synced to your DAW's timeline.
5. The **filter bar** solos the low, mid or high band — useful for hearing whether your low end is in the same ballpark as the reference. **Mono** folds to the mid channel; **Sides** solos the side channel. Pressing one disengages the other.
6. **Looping a section:** hold **Shift** and drag across the waveform. A loop region appears and Loop enables automatically. Add as many regions as you need. Click a region to make it the active loop; drag its edges to resize; click the `×` on its top-right to delete it. The **Loop** button toggles looping on and off — when off, the regions turn grey and clicks on them just move the playhead. The **Loop In / Loop Out** readout next to the Loop button shows the active region's time.
7. **Project Tracking** at the bottom counts your session time. Press **Start** to begin; **Stop** to pause. The button switches to **Waiting** if auto-pause kicks in due to inactivity, and back to counting as soon as audio returns. Use **Reset** (click twice to confirm) to clear the session and total counters.

---

## Known limitations

| | |
|---|---|
| **Unsigned build** | The plugin is not code-signed or notarized. macOS will warn you on first install — you may need to allow it in Privacy & Security and/or run the `xattr` command above. |
| **Latency** | The plugin reports 512 samples of latency to the host. Logic and other DAWs compensate automatically via Plugin Delay Compensation. This is used to smooth some internal state changes. |
| **Personal project** | Fixes happen when they happen — there is no support commitment. |

---

## Feedback

Open an issue on GitHub. If you're reporting a bug, please include:

- macOS or Windows version
- DAW and version
- Plugin format (AU or VST3)
- A short description of what you did and what happened

---

## License

Copyright (c) 2026 Šime Alavanja, Svarog Studio

Permission is granted to use this software for personal and commercial purposes. Redistribution in source or binary form, with or without modification, is permitted provided this notice is retained. This software is provided "as is", without warranty of any kind.
