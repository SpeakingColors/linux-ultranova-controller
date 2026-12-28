**UltraNova Controller v0.8.8**, for the Novation UltraNova: VST3, CLAP and standalone app.

**New in 0.8.8**
- **A second way to hear the synth: From the DAW.** The plugin has a side-chain input now. Plug the UltraNova's audio cables into your interface, choose "From the DAW" in the Sound box, and pick that input as the plugin's side chain in your DAW. Notes, knobs and sound are then on one track, the level meter works, and the plugin adds no delay of its own. The old way (the synth's USB sound, or an input the plugin opens itself) is still there; the two never play together. Tested in a stand-in host, not yet in every DAW.
- The Sound box says "In use by another program" in place of "no channels", and its hint says what to do.

**New in 0.8.7**
- **Linux: UltraNova USB Helper.** Linux before 7.4 has no driver for the UltraNova, so it had no MIDI port. The helper gives it one: double click `linux/UltraNova-USB-Helper`, press Install, enter your password once. It starts by itself at login, works for the plugin and for your DAW, steps aside when Linux brings its own driver, and has a Remove button. MIDI only: the sound comes through the audio cables. **Not tried on a real UltraNova yet**; tested with a make-believe synth.

**New in 0.8.6**
- Linux: the DAW keeps the computer keyboard while you use the window. You can play notes and press the space bar right after turning a knob. Only a text field takes the keys while you type in it. Tested in a stand-in window, not yet in every DAW.
- Linux: when the synth is plugged in but Linux has no driver for it, the window says "Needs the USB helper" in place of "Not found".

**New in 0.8.5**
- Linux: one library for every DAW. ~/.local/share/Studio 87/UltraNova Controller, also a DAW installed as a Flatpak (Bitwig, Reaper and Ardour from Flathub). What an older version kept elsewhere (~/.config/Studio 87, or a Flatpak DAW's own folder under ~/.var/app) is copied there once, the newer file wins, and the old folder stays with a note in it.

**New in 0.8.4**
- The window size, the MIDI port, the sound input and the MIDI channels are remembered. A new instance starts the way you last set it up; projects keep their own.
- Banks of the synth: patches show while they are read, another bank can be clicked meanwhile, and the view stays where you are. Reading never makes copies in My Patches; files named "UltraNova Bank A ..." there come from versions before 0.6.2 and can be moved to the trash (right-click).
- A sound input that is busy when a project opens is tried again.
- The zoom button shows the real size.

**Fixed in 0.8.3**
- Effects page: the knobs could not be turned, because an invisible layer lay over them. That covered the effect settings, the slot amounts, feedback and the FX wet level. The blue values can be dragged now too.

**New in 0.8.3**
- Hold a waveform window (oscillators and LFOs) and drag up or down to go through the shapes while you play. A click still opens the full list.
- Attack, decay, sustain and release knobs under every envelope graph, and bigger dots on the graph.
- After you move a control, the window checks that the synth took it. If it ignored it, the value is sent inside the whole sound instead. Not yet confirmed on the synth.

**New in 0.8.2**
- Arpeggiator swing (Effects page). The UltraNova document leaves it out; the number comes from Novation's MiniNova chart and fits real UltraNova patches. Not yet confirmed on the synth.
- Effects send (pre-FX level) can now be automated like every other control.
- Much smaller download.

**Fixed in 0.8.1: lists that had wrong names or missing choices** (now as in Novation's user guide, compared with 384 real patches)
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
- Back up your banks first (Librarian, right-click a bank).

One zip: Windows installer, macOS installer, Linux Flatpak and plain VST3, PDF manual, INSTALL.txt. The windows/, macos/ and linux/ folders say what to do. Works offline. Free and open source (AGPL-3.0). Not affiliated with Novation.
