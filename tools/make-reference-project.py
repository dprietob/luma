#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025 Luma Contributors
"""Genera el proyecto de referencia de Luma para pruebas manuales.

Crea una carpeta de proyecto con 12 pistas WAV sintéticas (desde efectos de
pocos segundos hasta ambientes de 20 minutos), 3 presets y 2 flows. Es el
mismo proyecto para todas las pruebas manuales del plan 2.0, así los
resultados de cada fase se pueden comparar.

Solo usa la biblioteca estándar de Python.

Uso:
    tools/make-reference-project.py [carpeta-destino]   (por defecto ./reference-project)
"""

import array
import json
import math
import random
import sys
import wave
from pathlib import Path

SAMPLE_RATE = 44100
NAME = "Referencia"

# (archivo, segundos, frecuencia, tipo)
TRACKS = [
    ("obertura.wav", 200, 220.0, "tone"),
    ("lluvia.wav", 232, 0.0, "noise"),
    ("ambiente_bosque.wav", 720, 0.0, "noise"),
    ("campana.wav", 12, 880.0, "bell"),
    ("trueno.wav", 88, 55.0, "noise"),
    ("viento.wav", 1200, 0.0, "noise"),
    ("pasos.wav", 45, 110.0, "tone"),
    ("piano_1.wav", 160, 261.6, "tone"),
    ("piano_2.wav", 125, 329.6, "tone"),
    ("tension.wav", 207, 73.4, "tone"),
    ("fantasma.wav", 3, 660.0, "bell"),
    ("final.wav", 300, 196.0, "tone"),
]


def write_wav(path: Path, seconds: int, freq: float, kind: str) -> None:
    """Escribe un WAV estéreo de 16 bits repitiendo un bloque de 1 s."""
    rng = random.Random(path.name)
    block = array.array("h")
    for i in range(SAMPLE_RATE):
        t = i / SAMPLE_RATE
        if kind == "noise":
            v = (rng.random() * 2 - 1) * 0.25
        elif kind == "bell":
            v = 0.5 * math.sin(2 * math.pi * freq * t) * math.exp(-3 * t)
        else:
            v = 0.35 * math.sin(2 * math.pi * freq * t) + 0.1 * math.sin(2 * math.pi * freq * 2 * t)
        s = int(max(-1.0, min(1.0, v)) * 32767)
        block.append(s)
        block.append(s)
    data = block.tobytes()
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SAMPLE_RATE)
        for _ in range(seconds):
            w.writeframes(data)


def channel(idx: int, name: str, track: str | None, volume: float = 0.8, **extra) -> dict:
    ch = {
        "id": idx,
        "name": name,
        "volume": volume,
        "pan": extra.pop("pan", 0.0),
        "color": extra.pop("color", "#e8601c"),
        "fadeSeconds": extra.pop("fadeSeconds", 2),
        "fadeMode": extra.pop("fadeMode", 0),
        "fadeMax": 1.0,
        "fadeMin": 0.0,
        "loop": extra.pop("loop", False),
        "aux": extra.pop("aux", False),
    }
    if track:
        ch["filePath"] = f"tracklist/{track}"
    ch.update(extra)
    return ch


def scene(channels: list[dict]) -> dict:
    return {"channelMasterVolume": 0.85, "channels": channels}


def node(nid: str, channel_id: int, x: int, y: int, **config) -> dict:
    cfg = {"pan": 0.0, "initialVolume": 0.8, "fadeMax": 1.0, "fadeMin": 0.0,
           "fadeSeconds": 3, "fadeMode": 1, "loop": False, "startSeconds": 0.0}
    cfg.update(config)
    return {"id": nid, "channelId": channel_id, "x": x, "y": y, "config": cfg}


def edge(src: str, dst: str, trigger: str, seconds: int = 0,
         origin: str = "none", target: str = "play") -> dict:
    return {"from": src, "to": dst, "trigger": {"type": trigger, "seconds": seconds},
            "originAction": origin, "targetAction": target}


def main() -> int:
    dest = Path(sys.argv[1] if len(sys.argv) > 1 else "reference-project").resolve()
    project_dir = dest / NAME
    track_dir = project_dir / "tracklist"
    track_dir.mkdir(parents=True, exist_ok=True)

    for name, seconds, freq, kind in TRACKS:
        path = track_dir / name
        if not path.exists():
            print(f"  {name} ({seconds} s)")
            write_wav(path, seconds, freq, kind)

    names = [t[0] for t in TRACKS]
    preset1 = scene([
        channel(0, "Obertura", names[0], 0.8, color="#ff6b2c"),
        channel(1, "Lluvia", names[1], 0.6, loop=True, color="#60a5fa", fadeSeconds=3),
        channel(2, "Bosque", names[2], 0.7, loop=True, aux=True, color="#34d399", fadeSeconds=4),
        channel(3, "Campana", names[3], 1.0, pan=0.3, color="#a78bfa"),
        channel(4, "Trueno", names[4], 0.9, color="#f472b6",
                effects={"reverbEnabled": True, "reverbRoomSize": 0.8, "reverbMix": 0.35}),
        channel(5, "Viento", names[5], 0.5, loop=True, pan=-0.6),
        channel(6, "Pasos", names[6], 0.7, pan=0.2),
        *[channel(i, f"CH {i + 1:02d}", None) for i in range(7, 12)],
    ])
    preset2 = scene([
        channel(0, "Piano 1", names[7], 0.8, color="#fbbf24"),
        channel(1, "Piano 2", names[8], 0.8, color="#fbbf24"),
        channel(2, "Bosque", names[2], 0.5, loop=True, aux=True, color="#34d399"),
        channel(3, "Tensión", names[9], 0.7, color="#f87171",
                effects={"delayEnabled": True, "delayTime": 350, "delayMix": 0.25}),
        channel(4, "Fantasma", names[10], 1.0, color="#a78bfa",
                effects={"pitchEnabled": True, "pitchSemitones": -3}),
        *[channel(i, f"CH {i + 1:02d}", None) for i in range(5, 12)],
    ])
    preset3 = scene([
        channel(0, "Final", names[11], 0.8, color="#ff6b2c"),
        channel(1, "Viento", names[5], 0.4, loop=True),
        *[channel(i, f"CH {i + 1:02d}", None) for i in range(2, 12)],
    ])
    empty = [{} for _ in range(7)]

    flows = [
        {"id": "f1", "name": "Apertura", "preset": 0,
         "nodes": [node("n1", 0, 260, 120), node("n2", 1, 260, 300),
                   node("n3", 3, 520, 120), node("n4", 2, 520, 300, loop=True)],
         "edges": [edge("start", "n1", "immediate"),
                   edge("start", "n2", "elapsed", 5, target="fadeIn"),
                   edge("n1", "n3", "finish"),
                   edge("n2", "n4", "elapsed", 20, origin="fadeOut", target="fadeIn")]},
        {"id": "f2", "name": "Escena de tensión", "preset": 1,
         "nodes": [node("n1", 3, 260, 120), node("n2", 4, 520, 120), node("n3", 0, 520, 300)],
         "edges": [edge("start", "n1", "immediate", target="fadeIn"),
                   edge("n1", "n2", "elapsed", 8),
                   edge("n2", "n3", "finish", origin="none", target="fadeIn")]},
    ]

    root = {
        "schemaVersion": 1,
        "trackLibraryPaths": [],
        "tracks": [f"tracklist/{n}" for n in names],
        "activePreset": 0,
        "channelCount": 12,
        "presets": [preset1, preset2, preset3, *empty],
        "channelOrder": list(range(12)),
        "gridMode": False,
        "audioOutputs": {"main": "", "aux": ""},
        "flows": flows,
    }
    project_file = project_dir / f"{NAME}.luma"
    project_file.write_text(json.dumps(root, indent=4, ensure_ascii=False), encoding="utf-8")
    print(f"Proyecto de referencia: {project_file}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
