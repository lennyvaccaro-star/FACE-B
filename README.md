# FACE B
Crate digging inside your DAW, by LE2NY / VELOURS. VST3 and AU for Mac, VST3 for Windows.

Press **Next record**: FACE B finds a freely licensed record on the Internet Archive, splits it into vocals, drums, bass and music, finds its tempo and key, cuts it onto 7 pads and locks them to your project. Drag WAV or MIDI out, or drop your own sound in.

- Pads play with the notes C to F#, in any octave
- Filters: place, decade, style, hits or obscure, licence
- Key lock, pitch, tape, tone, vinyl dust, slowed mode, 16-step sequencer
- Credits: copies the attribution text of every record used
- SAMPLETTE tab: browse samplette.io inside the plugin (listening only)

**Licences.** "OK to sell" keeps public domain, CC0 and CC BY. Licences are declared by whoever uploaded the record: check its page before a release.

## Build
`cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`

Tests: add `-DFACEB_TESTS=ON`, then run `faceb_host_test <song> <out folder>` or `faceb_host_test --online`.
