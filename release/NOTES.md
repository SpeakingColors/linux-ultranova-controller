**UltraNova Controller v0.8.1**, for the Novation UltraNova: VST3, CLAP and standalone app.

**Fixed: lists that had wrong names or missing choices** (now as in Novation's user guide, compared with 384 real patches)
- Modulation sources: the LFO entries were in the wrong order, so choosing Lfo1+/- picked another one.
- Waveforms: all 72 (34 waves, 36 wavetables, 2 audio inputs). Before, most numbers showed the wrong name.
- Portamento mode was the wrong way round. Noise types, arpeggiator modes and octaves (now 1 to 8), start phase (now every 3 degrees) and fixed note (now any note) are right.
- Unison voices: Off, 2, 3, 4. Pre-glide works.

**Better in the DAW**
- Automation lanes show words (LP24, 180 deg, Lfo1+/-) and use their whole height.
- The Last Parameter display shows words too.

**Fixed: installers**
- The uninstaller finds the saved patches (it still asks before it deletes them).

**Good to know**
- If you automated one of the list controls with v0.8.0, check that lane: the lists have their real length now.
- The UltraNova has no MPE.
- Early build: back up your banks first (Librarian, right-click a bank).

One zip: Windows installer, macOS installer, Linux Flatpak and plain VST3, PDF manual, INSTALL.txt. The windows/, macos/ and linux/ folders say what to do. Works offline. Free and open source (AGPL-3.0). Not affiliated with Novation.
