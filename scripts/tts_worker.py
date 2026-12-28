import os
import re
import subprocess
import sys

os.environ.setdefault("OMP_NUM_THREADS", "3")
os.environ.setdefault("OPENBLAS_NUM_THREADS", "3")

import torch
import numpy as np
from scipy.io.wavfile import write

torch.set_num_threads(3)
torch.set_num_interop_threads(1)

PROJECT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF_WAV = os.path.join(PROJECT_DIR, "raya_ref.wav")
TMP_WAV = "/tmp/raya_tts.wav"
MP3_WAV = "/tmp/raya_tts_raw.wav"

# Эталон голоса Райи (если лежит рядом) используется как ориентир тона;
# основная стилизация — цепочка ffmpeg: подъём тона + «голографические» эффекты.
RAYA_FILTER = (
    "lavfi=[asetrate=48000*1.12,aresample=48000,atempo=0.92,"
    "highpass=f=180,equalizer=f=3200:t=q:w=1.2:g=3,"
    "aecho=0.8:0.86:14:0.22,flanger=delay=1.2:depth=0.6:regen=10:width=35:speed=1.3]"
)

model = None


def get_model():
    global model
    if model is None:
        model, _ = torch.hub.load(
            repo_or_dir="snakers4/silero-models",
            model="silero_tts",
            language="ru",
            speaker="v4_ru",
            trust_repo=True,
        )
        model.to(torch.device("cpu"))
    return model


def clean_text(t: str) -> str:
    t = re.sub(r"\[.*?\]", "", t)
    t = re.sub(r"[*_`#>~]", "", t)
    return " ".join(t.split()).strip()


def play(text: str) -> None:
    audio = get_model().apply_tts(text=text, speaker="xenia", sample_rate=48000)
    wav_data = (audio.numpy() * 32767).astype(np.int16)
    write(TMP_WAV, 48000, wav_data)
    subprocess.run(["pkill", "-9", "-x", "mpv"], stderr=subprocess.DEVNULL)
    cmd = [
        "mpv", "--no-video", "--really-quiet",
        "--af=" + RAYA_FILTER,
        TMP_WAV,
    ]
    subprocess.Popen(cmd, env={**os.environ, "OMP_NUM_THREADS": "3"})


for line in sys.stdin:
    text = clean_text(line)
    if not text:
        continue
    try:
        play(text)
    except Exception as e:
        print(f"TTS err: {e}", file=sys.stderr, flush=True)
