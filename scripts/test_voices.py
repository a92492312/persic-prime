import time, subprocess, torch
import numpy as np
from scipy.io.wavfile import write

model, _ = torch.hub.load(repo_or_dir='snakers4/silero-models', model='silero_tts', language='ru', speaker='v4_ru', trust_repo=True)
model.to(torch.device('cpu'))

presets = [
    ("1. Baya (Строгий ИИ)", "baya", "lavfi=[asetrate=48000*1.03,aresample=48000,atempo=1.02,aecho=0.8:0.88:12:0.15,equalizer=f=2800:t=q:w=1.2:g=4]"),
    ("2. Xenia (Звонкая голограмма)", "xenia", "lavfi=[asetrate=48000*1.06,aresample=48000,atempo=1.0,flanger=delay=1.5:depth=1.2:regen=15:width=50:speed=1.5]"),
    ("3. Baya (Глубокий кибер-синтез)", "baya", "lavfi=[asetrate=48000*0.97,aresample=48000,atempo=1.05,aecho=0.8:0.85:8:0.25,highpass=f=180,equalizer=f=3500:t=q:w=1.5:g=5]")
]

text = "Пилот, ядро сознания Райя Прайм онлайн. Все системы терминала в норме."

for name, spk, flt in presets:
    print(f"Играет: {name}")
    audio = model.apply_tts(text=text, speaker=spk, sample_rate=48000)
    write("/tmp/test_raya.wav", 48000, (audio.numpy() * 32767).astype(np.int16))
    subprocess.run(["mpv", "--no-video", "--really-quiet", f"--af={flt}", "/tmp/test_raya.wav"])
    time.sleep(0.5)
