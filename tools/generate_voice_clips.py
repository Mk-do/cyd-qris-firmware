#!/usr/bin/env python3
import argparse
import os
import struct
import subprocess
import tempfile
import wave
from pathlib import Path


CLIPS = [
    ("NOTIFICATION", "Pembayaran diterima"),
    ("TOO_LARGE", "Nominal terlalu besar"),
    ("NOL", "nol"),
    ("SATU", "satu"),
    ("DUA", "dua"),
    ("TIGA", "tiga"),
    ("EMPAT", "empat"),
    ("LIMA", "lima"),
    ("ENAM", "enam"),
    ("TUJUH", "tujuh"),
    ("DELAPAN", "delapan"),
    ("SEMBILAN", "sembilan"),
    ("SEPULUH", "sepuluh"),
    ("SEBELAS", "sebelas"),
    ("BELAS", "belas"),
    ("PULUH", "puluh"),
    ("RATUS", "ratus"),
    ("SERATUS", "seratus"),
    ("SERIBU", "seribu"),
    ("RIBU", "ribu"),
    ("JUTA", "juta"),
    ("MILIAR", "miliar"),
    ("TRILIUN", "triliun"),
    ("RUPIAH", "rupiah"),
]
SAMPLE_RATE = 8000


def synthesize(executable, text, directory):
    output = Path(directory) / "clip.wav"
    subprocess.run(
        [executable, "-v", "id", "-s", "135", "-p", "48", "-a", "160",
         "-w", str(output), text],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    with wave.open(str(output), "rb") as wav:
        channels = wav.getnchannels()
        width = wav.getsampwidth()
        source_rate = wav.getframerate()
        raw = wav.readframes(wav.getnframes())
    if channels != 1 or width != 2:
        raise ValueError(f"Unexpected WAV format for {text!r}: {channels}ch/{width}B")

    source = struct.unpack("<" + "h" * (len(raw) // 2), raw)
    target_count = max(1, round(len(source) * SAMPLE_RATE / source_rate))
    resampled = []
    for index in range(target_count):
        position = index * source_rate / SAMPLE_RATE
        left = min(int(position), len(source) - 1)
        right = min(left + 1, len(source) - 1)
        fraction = position - left
        resampled.append(round(source[left] * (1 - fraction) + source[right] * fraction))

    threshold = 220
    active = [i for i, sample in enumerate(resampled) if abs(sample) > threshold]
    if active:
        padding = SAMPLE_RATE // 30
        resampled = resampled[max(0, active[0] - padding):min(
            len(resampled), active[-1] + padding + 1
        )]
    peak = max((abs(sample) for sample in resampled), default=1)
    gain = min(1.0, 24500 / peak)
    pcm = bytes(
        max(0, min(255, 128 + round(sample * gain / 256)))
        for sample in resampled
    )
    return pcm


def write_header(path, clips):
    pcm = bytearray()
    descriptors = []
    for name, samples in clips:
        if len(samples) > 65535:
            raise ValueError(f"Clip {name} is too long")
        descriptors.append((len(pcm), len(samples)))
        pcm.extend(samples)

    lines = [
        "#pragma once",
        "",
        "#include <Arduino.h>",
        "",
        "enum VoiceId : uint8_t {",
    ]
    lines.extend(f"  VOICE_{name}," for name, _ in clips)
    lines.extend([
        "  VOICE_COUNT",
        "};",
        "",
        "struct VoiceClip { uint32_t offset; uint16_t length; };",
        f"static constexpr uint32_t VOICE_SAMPLE_RATE = {SAMPLE_RATE};",
        "static const uint8_t VOICE_PCM[] PROGMEM = {",
    ])
    for index in range(0, len(pcm), 20):
        chunk = pcm[index:index + 20]
        lines.append("  " + ", ".join(str(byte) for byte in chunk) + ",")
    lines.extend(["};", "", "static const VoiceClip VOICE_CLIPS[VOICE_COUNT] PROGMEM = {"])
    lines.extend(f"  {{{offset}, {length}}}," for offset, length in descriptors)
    lines.extend(["};", ""])
    Path(path).write_text("\n".join(lines), encoding="ascii")


def main():
    parser = argparse.ArgumentParser(description="Generate offline Indonesian CYD speech clips")
    parser.add_argument("--espeak", default=os.environ.get("ESPEAK_NG", "espeak-ng"))
    parser.add_argument("--output", default="include/VoiceClips.h")
    args = parser.parse_args()

    clips = []
    with tempfile.TemporaryDirectory(prefix="cyd-voice-") as temp_dir:
        for name, text in CLIPS:
            clips.append((name, synthesize(args.espeak, text, temp_dir)))
    write_header(args.output, clips)
    total_bytes = sum(len(samples) for _, samples in clips)
    print(f"Wrote {len(clips)} Indonesian speech clips ({total_bytes} bytes PCM) to {args.output}")


if __name__ == "__main__":
    main()
