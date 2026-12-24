# StepSeq 303 (VST3)

## Build without a compiler
1. Create a GitHub repository and upload everything here, including the hidden `.github` folder.
2. Open Actions > build > Run workflow. Download the artifact for your system.
3. Unzip and copy `StepSeq 303.vst3` to
   Windows: `C:\Program Files\Common Files\VST3`   Mac: `/Library/Audio/Plug-Ins/VST3`
   Mac, unsigned build: `xattr -cr "/Library/Audio/Plug-Ins/VST3/StepSeq 303.vst3"`
4. Rescan plugins in Ableton or Reason.

Local build: `cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`

## Use
- STEP REC, then play as many notes as "Steps" (default 16). REST enters a rest. Playback starts itself.
- The lowest held key transposes (sequence is read as being in C). "Keep octave" on: Bb3 + D = C3, off: C4.
- Note fields: drag, or double-click and type (C2, A#2, rest). C4 = middle C.
- "DAW sync" on: starts and stops with the DAW. Off: free-runs at "Free BPM" when the DAW is stopped.

## Serum / external synths (Ableton)
On Serum's MIDI track set "MIDI From" to the StepSeq track, choose StepSeq 303 below it, Monitor = In.
Sends notes, accent as velocity, slide as overlapping notes + CC65, step CV as CC74 (selectable).
Use mono/legato in Serum for slides.

Reason does not accept MIDI or CV from plugins, so this routing does not work there.

## CV voltage (DC-coupled interface only)
Enable the two CV outputs and route them to interface outputs, never to speakers.
Pitch (0 V = C2) and Gate; Accent and Filter. Assumes full scale = 10 V, so calibrate for your interface.

## Samples
"Load sample" takes WAV, AIFF or FLAC (first 30 s, left channel), loops it and treats it as recorded at C2.
The project stores the file path, not the audio, so keep the file where it is.

## Version 3
Either oscillator can be Wavetable or AFM (phase modulation of the chosen table). Each table has 32 frames; WT pos
picks one, modulated by ADSR, mod ENV, LFO and step CV. A loaded file whose length is a multiple of 2048 samples
(Serum-style) is read as a wavetable; other files play as samples, with WT pos moving the start point.

## Version 4
Chorus and tempo-synced delay. LFO sync from 4/1 to 1/32 (turn "sync" on; the Hz knob is then ignored).
Pitch knob works on every sound. Start and end apply to loaded samples, not wavetables.
Loaded samples have their root pitch detected and are retuned to play in key. Noisy or chordal material may
not be detected (it is then treated as C2); octave errors can be corrected with the Pitch knob.

## Version 8
LP24/HP24, stereo VU, stereo width, waterfall removed. Four patterns, each with its own notes, slides, accents,
CV and step count, saved with the project. Pattern is automatable. Projects from earlier versions load into pattern 1.

## Version 9: key and scale
Set Key and Scale. "Start note" rewrites the current pattern to begin on the chosen note; with a scale on, notes move
by scale steps and only notes in the scale can be chosen. A held key transposes during playback, measured from Key,
and stays in the scale. With a scale on, out-of-scale notes are played as the scale note below.
