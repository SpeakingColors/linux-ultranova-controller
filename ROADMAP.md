# Roadmap: UltraNova controller

## Now
- [ ] Try v0.8.6 on a real UltraNova: effect knobs, envelope knobs, tweak knobs, modulation slots (Patch Up and Down work)
- [ ] Confirm two controls that the UltraNova document leaves out: arpeggiator swing (NRPN 1:68) and effects send (CC 58)
- [ ] Try it in Bitwig and Studio One, on Linux and macOS

## Later
- [ ] Find out which bytes the synth changes when it stores a patch (up to 8 in each)
- [ ] Reset (Init) for one section or the whole sound
- [ ] Drag a bank out of the window; own category and genre lists

## Done
- [ ] UltraNova USB Helper on a real synth: connect, read a bank, store a patch
- [x] 0.8.7: UltraNova USB Helper for Linux before 7.4 (helper/)
- [x] 0.8.6: the DAW keeps the computer keyboard on Linux; "Needs the USB helper" when the synth is plugged in without a driver
- [x] 0.8.5: Linux: one data folder for every DAW, also Flatpak ones
- [x] 0.8.4: remembers window size, ports and channels; smoother bank reading
- [x] 0.8.3: effect knobs reachable, waveforms by dragging, envelope knobs, a check that the synth took each control
- [x] 0.8.2: arpeggiator swing, effects send as a normal automatable control, much smaller download
- [x] 0.8.1: lists as in the user guide, words in automation lanes, pre-glide
- [x] 0.8.0: preset browser, all LFOs, envelopes, 20 modulation slots, settings of every effect, live Animate page
- [x] 0.7: works inside DAWs (VST3, CLAP) with its own connection, USB sound and keyboard; confirmed in Ableton Live on a real UltraNova
- [x] 0.6: live banks, storing patches and banks with backup and read-back; confirmed on a real UltraNova
- [x] Librarian, installers, manual, tests against a simulated synth
