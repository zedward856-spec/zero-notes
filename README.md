# Zero Notes

Voice notes with on-device speech-to-text for the **M5Stack CardputerZero**. Press **R**, talk, press **OK**: the note is saved, and a few seconds later its words appear under it. Everything runs on the device, with no account, no internet and no cloud.

Install it from the CardputerZero app store, or build it yourself (below).

## Features

- **Record:** up to 10 minutes per note, with a live level meter. Saved as 16 kHz mono `.wav` and levelled on save so the small microphone plays back clearly. Works with PulseAudio/PipeWire, and records straight from the audio chip when no sound server runs.
- **Transcribe:** [whisper.cpp](https://github.com/ggml-org/whisper.cpp) with Whisper's `tiny.en` model, in the background, one note at a time. About real time on the CardputerZero (an 11 s clip takes about 12 s), using about 60 MB of memory. English only.
- **Play:** **Space** plays or pauses; left/right jump 5 s.
- **Edit and search:** **E** edits a transcript (your text is kept), **S** searches every note, **D** deletes.
- **Files:** `~/Notes/Audio/<date>-<time>.wav` with a `.txt` of the words next to it.

## Keys

Arrows **F X Z C** (no Fn needed) or Fn + `; . , /`. **R** record, **OK** open/save, **Space** play, **E** edit, **S** search, **D** delete, **T** retry a transcript, **M** sound effects, **ESC** back. Hold **ESC** to quit.

## Building

The `.deb` for the CardputerZero (arm64) is cross-compiled with Zig:

```sh
# speech-to-text, not kept in this repo:
git clone --depth 1 --branch v1.9.6 https://github.com/ggml-org/whisper.cpp third_party/whisper.cpp
mkdir -p third_party/models && curl -L -o third_party/models/ggml-tiny.en-q5_1.bin \
  https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-tiny.en-q5_1.bin

VERSION=0.1.6 ZIG=<zig 0.13> tools/build-deb.sh
```

The header of `tools/build-deb.sh` lists everything it uses. A desktop build with SDL runs on a PC (`ZNOTES_DEMO=1` fills it with sample notes):

```sh
cmake --preset linux-x86-64 && cmake --build build/linux-x86-64
```

## Licences

- Zero Notes: MIT ([LICENSE](LICENSE)).
- whisper.cpp (MIT) and the Whisper `tiny.en` model (MIT, OpenAI) are fetched for the build and bundled in the package.
- miniaudio (`third_party/miniaudio`): public domain or MIT-0.
- Fonts in `assets/fonts/`: see [assets/fonts/LICENSE.txt](assets/fonts/LICENSE.txt).
