# CHANGELOG

## 0.3.0

### Features

- _Add peak envelope computation as feature on the rendered sound (transmitted via MIDI to listeners)_ Disabled
- Convert most of the operation in the audio loop to q15 while introducing a VoiceAllocator and Voice class
- Change project main structure (.h files in a dedicated src/ folder)
- Possibility to pass up to 8 voices at sample rate 48000 (up to 4 voices at 96000)
- The amp is now computed per sample
- Each voice gets its own filter
- Switch single press/double press to access the engine selection screen and the all-parameter screen from the oscilloscope
- Envelope release jumps to a range from 1ms to +20s
- Reduced bundle/image size by building it for Pico instead of PicoW
- New UI for the live mode
- Add experimental new "Sluggish Mode" where wavetables are filled (from 2 to 16 tables can be saved), and blended between each other to give a nice evolving shape based on raw wavetable snaptshots.
- Add phase ratio and phase offset control per wavetable
- Add new higher resolution protocol to have 16bits resolution values for CC and Pitchwheel instead of 7bits and 14bits
- LISA is now also an USB audio microphone, so once plugged via USB, you could entirely remove the PCM-1502 module and record/listen directly from the host (tested on linux, but should work for macos, not sure for windows though)
- Add stereo spread and different placement mode for voices.
- LISA v0.3.0 needs [Nallely](https://github.com/dr-schlange/nallely-midi) >= 0.7.0 to use the HR protocol and all the features introduced in this version (stereo spread, phase ratio/offset, sluggish mode parameters). Without Nallely, everything stays reachable with regular MIDI.
- Add config file to quickly setup different combination for LISA
- Add support for extra switch (currently used to enable b1 to b4), which is also sent as CC
- Add new way of mapping pots from the parameter menu
- Add possibility to map any parameter to any pot fromthe parametere menu (custom row per layer)
- Add modal to see where we need to catchup (usefull when switching between layers)
- Add a per-voice ring modulator
- Add filter envelope amount (bipolar, centre is off: each note envelope opens or closes its filter around the cutoff)

### Fixes

- UI refreshing too much in the menus
- invert_rect now uses a better API (faster)
- avoid multiple read of the ADC
- filter cutoff: the upper half of the knob/CC range had no effect and the lower part was not audible, the whole range now sweeps a wider range
- lock/release issue on USB-MIDI (issue made visible with the introduction of the USB-HighResolution protocol)

## 0.2.0

### Features

- Add level-mix for each wavetable
- Add detune parameter and change the way detune is applied for unison mode
- Add special command on CC 126 to pull LISA current configuration
- Add new mode for writing in the wavetables: scroll, manual, and manual interpolated. Scroll pushes the new values at the end of the wavetable all the time, manual lets you target a specific index where to write in the wavetable, and manual interpolated let's you target a specific index, but interpolate values between the old and new position.
- Add Python/numpy simulator for the LISA live engine that you can load direcly in Nallely

## 0.1.0

### Features

- Add unison mode
- Add mono mode

### Changes

- Voices pitch is now float instead of an int

### Fixes

- Fix sneaky bug on filter type selection

## 0.0.1 -- Initial Version

First LISA release since fork from Vija v1.0.2

### Features

- Refactoring code to isolate each control part
- Add Kinetic parameters
- Add all parameters quick access from oscilloscope display
- Add parameter/potentiometer configuration
- Add new config parameter save & load
- Add MIDI controller mode
- Add LIVE engine: live dynamic wavetables with bilinear interpolation using timbre/color
- Add dedicated oscilloscope for LIVE engine
- Add gain parameter
- Add fm slew parameter (control slew between FM jumps if FM is modulated)
- Adapt original VIJA attack/release time and computation
- Pass most of computation in the audio loop to fixed point
- USB MIDI, UI, Controls on core0, audio on core1
