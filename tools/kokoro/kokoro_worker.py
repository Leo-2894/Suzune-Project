# -*- coding: utf-8 -*-
"""스즈네 일본어 더빙용 로컬 Kokoro 작업자. 런타임(SUZUNE_KOKORO_RUNTIME)의 Python 으로 실행한다.
출처: CPP_A tools/kokoro/kokoro_worker.py(persona-horikita-04)를 가져와 런타임·출력 폴더를 환경 변수로만 받고 네트워크 차단을 넓혔다.

표준 입출력 JSON 줄 — 네트워크 포트 없음, 실행 중 외부 접속 금지(socket.connect 를 막는다).
  시작:  {"ready": true, "voice": {...}, "speed": s}            (모델 1회 적재)
  요청:  {"id": n, "text": "<일본어>", "out": "<SUZUNE_KOKORO_OUT 안의 .wav>", "voice": "<voice.json 의 presets 이름, 선택>", "tempo": "<배수(예: 1.300) 또는 tempos 이름, 선택>"}
  응답:  {"id": n, "ok": true, "path": ..., "ms": 합성시간, "seconds": 길이} 또는 {"id": n, "ok": false, "error": ...}
  --check: 적재·짧은 합성 한 번만 하고 끝낸다(설치 확인).

GPL 부품(kokoro-onnx 의 phonemizer·espeak-ng)을 쓰지 않으려고 onnxruntime 을 직접 부른다. 입력 형식(토큰 앞뒤 0,
토큰 길이로 고르는 음색 벡터, float 속도)은 kokoro-onnx(MIT, github.com/thewh1teagle/kokoro-onnx)와 같다.
일본어 음소는 misaki(Apache-2.0)·fugashi·unidic-lite, 어휘는 hexgrad/Kokoro-82M config.json(Apache-2.0)."""
import json, os, re, socket, sys, time, types, wave

def _no_network(*a, **k):
    raise OSError("kokoro_worker: network access is disabled")
socket.socket.connect = _no_network          # 실행 중 외부 전송 없음(사전 다운로드 시도 등도 실패하게)
socket.create_connection = _no_network
socket.socket.connect_ex = _no_network
socket.socket.sendto = _no_network

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
RT = os.environ["SUZUNE_KOKORO_RUNTIME"]  # 앱이 항상 정해 준다
OUT_DIR = os.path.realpath(os.environ["SUZUNE_KOKORO_OUT"])
VOICE_FILE = os.path.join(HERE, "voice.json")
MODEL_SHA = {"kokoro-v1.0.int8.onnx": "6e742170d309016e5891a994e1ce1559c702a2ccd0075e67ef7157974f6406cb",
             "voices-v1.0.bin": "bca610b8308e8d99f32e6fe4197e7ec01679264efed0cac9140fe9c29f1fbf7d",
             "config.json": "5abb01e2403b072bf03d04fde160443e209d7a0dad49a423be15196b9b43c17f"}
SAMPLE_RATE = 24000
MAX_TOKENS = 510
MAX_TEXT = 400

def sha256(path):
    import hashlib
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()

# 앱이 설치한 런타임(Issue #103)에는 아래 두 패키지가 없다. 있는 런타임에서는 전처럼 진짜를 쓴다.
# mojimoji(컴파일이 필요하다)에서 misaki 가 부르는 두 변환만 같은 결과로 옮겼다. 전체 코드 포인트에서 원본과 대조했다.
_WIDE = {c: c - 0xFEE0 for c in range(0xFF01, 0xFF5F) if c not in (0xFF02, 0xFF07, 0xFF40)}
_WIDE.update({0x2018: 0x60, 0x2019: 0x27, 0x201D: 0x22, 0x3000: 0x20, 0xFFE5: 0xA5})
_KANA = dict(zip(map(chr, range(0xFF61, 0xFFA0)),
                 "。「」、・ヲァィゥェォャュョッーアイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワン゛゜"))
_MARKED = {"ｳﾞ": "ヴ"}
_MARKED.update({h + "ﾞ": chr(ord(_KANA[h]) + 1) for h in "ｶｷｸｹｺｻｼｽｾｿﾀﾁﾂﾃﾄﾊﾋﾌﾍﾎ"})
_MARKED.update({h + "ﾟ": chr(ord(_KANA[h]) + 2) for h in "ﾊﾋﾌﾍﾎ"})

def zen_to_han(text, kana=False):   # misaki 는 kana=False 로만 부른다: 전각 영숫자·기호를 반각으로
    return text.translate(_WIDE)

def han_to_zen(text, digit=False, ascii=False):   # misaki 는 둘 다 False 로만 부른다: 반각 가나를 전각으로
    return re.sub("|".join(_MARKED) + "|[｡-ﾟ]", lambda m: _MARKED.get(m.group()) or _KANA[m.group()], text)

def stand_ins():
    try:
        import mojimoji
    except ImportError:
        sys.modules["mojimoji"] = types.SimpleNamespace(zen_to_han=zen_to_han, han_to_zen=han_to_zen)
    try:
        import pyopenjtalk
    except ImportError:   # misaki.ja 가 맨 위에서 불러오지만 여기서 쓰는 방식(cutlet)은 부르지 않는다. 큰 사전 두 개가 함께 빠진다
        sys.modules["pyopenjtalk"] = types.ModuleType("pyopenjtalk")

class Engine:
    def __init__(self, verify=True):
        models = os.path.join(RT, "models")
        for name, want in MODEL_SHA.items():
            path = os.path.join(models, name)
            if not os.path.isfile(path):
                raise RuntimeError("model file missing: %s" % name)
            if verify and sha256(path) != want:
                raise RuntimeError("model hash mismatch: %s" % name)
        import onnxruntime as rt
        stand_ins()
        from misaki import ja
        self.session = rt.InferenceSession(os.path.join(models, "kokoro-v1.0.int8.onnx"), providers=["CPUExecutionProvider"])
        with open(os.path.join(models, "config.json"), encoding="utf-8") as f:
            self.vocab = json.load(f)["vocab"]
        voices = np.load(os.path.join(models, "voices-v1.0.bin"))
        conf = json.load(open(VOICE_FILE, encoding="utf-8"))
        self.mix, self.speed = conf["voices"], float(conf.get("speed", 1.0))
        def blend(mix):
            total = sum(mix.values())
            return sum(voices[name] * (w / total) for name, w in mix.items())   # (510, 1, 256)
        self.style = blend(self.mix)
        self.presets = {name: blend(mix) for name, mix in conf.get("presets", {}).items()}
        self.tempos = conf.get("tempos", {})
        self.pace, self.basic = conf.get("pace", {}), conf.get("basic", "")
        self.g2p = ja.JAG2P()

    def tokens(self, text):
        phonemes, _ = self.g2p(text)
        ids = [self.vocab[c] for c in " ".join(phonemes.split()) if c in self.vocab]
        return ids, len("".join(phonemes.split()))

    def rate(self, voice, tempo, text="", size=0):
        """VOICEVOX 의 배수를 같은 문장의 길이가 비슷해지는 Kokoro 의 speed 로 바꾼다(Issue #162). 모르는 값은 기본 배수로 읽는다."""
        try:
            times = float(self.tempos.get(tempo) or tempo)
        except (TypeError, ValueError):
            times = self.speed
        times = min(max(times, 0.5), 2.0) if times == times else self.speed
        table = self.pace.get(voice) or self.pace.get(self.basic)
        speed = float(np.interp(times, *zip(*table))) if table else times
        # VOICEVOX 는 쉼표와 문장 앞뒤에서 쉬지만 Kokoro 는 거의 쉬지 않는다. 짧은 문장일수록 그 차이가 커서 그만큼 천천히 말한다(재서 정한 값)
        rests = text.count("、") + len(re.findall("[。！？!?](?=.)", text))
        return speed * max(0.45, 1 / (1 + (6 * rests + 6) / size)) if size else speed

    def synth(self, text, voice=None, tempo=None):
        style = self.presets.get(voice, self.style)    # 모르는 이름과 빈 값은 기본 목소리
        ids, size = self.tokens(text)
        speed = self.rate(voice, tempo, text, size)
        if not ids:
            raise ValueError("no phonemes")
        chunks = [ids[i:i + MAX_TOKENS] for i in range(0, len(ids), MAX_TOKENS)]
        audio = []
        for c in chunks:
            out = self.session.run(None, {"tokens": np.array([[0, *c, 0]], dtype=np.int64),
                                          "style": style[len(c)].astype(np.float32),
                                          "speed": np.array([speed], dtype=np.float32)})[0]
            audio.append(np.asarray(out, dtype=np.float32).reshape(-1))
        return trim(np.concatenate(audio))

def trim(audio, head=0.05, tail=0.15):
    """조각 앞뒤 무음을 자른다 — 문장 단위로 이어 틀 때 조각마다 붙는 무음이 말속도를 13% 늦췄다(실측). 문장 사이 쉼은 tail 만큼 남긴다."""
    frame = int(SAMPLE_RATE * 0.01)
    n = len(audio) // frame
    if n < 3:
        return audio
    rms = np.sqrt((audio[:n * frame].reshape(n, frame) ** 2).mean(axis=1))
    loud = np.where(rms > max(rms.max() * 0.02, 1e-4))[0]
    if not len(loud):
        return audio
    start = max(0, loud[0] * frame - int(SAMPLE_RATE * head))
    end = min(len(audio), (loud[-1] + 1) * frame + int(SAMPLE_RATE * tail))
    return audio[start:end]

def write_wav(path, audio):
    pcm = (np.clip(audio, -1.0, 1.0) * 32767).astype("<i2").tobytes()
    tmp = path + ".tmp"
    with wave.open(tmp, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SAMPLE_RATE); w.writeframes(pcm)
    os.replace(tmp, path)

def safe_out(path):
    real = os.path.realpath(path)
    if not (real.lower().startswith(OUT_DIR.lower() + os.sep) and real.lower().endswith(".wav")):
        raise ValueError("output path must be a .wav inside %s" % OUT_DIR)
    return real

def handle(engine, req):
    text = str(req.get("text") or "").strip()
    if not text or len(text) > MAX_TEXT:
        raise ValueError("text empty or too long")
    out = safe_out(str(req.get("out") or ""))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    t = time.perf_counter()
    audio = engine.synth(text, str(req.get("voice") or ""), str(req.get("tempo") or ""))
    write_wav(out, audio)
    return {"path": out, "ms": round((time.perf_counter() - t) * 1000), "seconds": round(len(audio) / SAMPLE_RATE, 3)}

def emit(obj):
    sys.stdout.write(json.dumps(obj, ensure_ascii=False) + "\n")
    sys.stdout.flush()

def main():
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stdin.reconfigure(encoding="utf-8")
    try:
        engine = Engine()
    except Exception as e:
        emit({"ready": False, "error": str(e)[:300]})
        return 2
    if "--check" in sys.argv:
        audio = engine.synth("わかったわ。")
        emit({"ready": True, "check": "ok", "seconds": round(len(audio) / SAMPLE_RATE, 3)})
        return 0
    emit({"ready": True, "voice": engine.mix, "speed": engine.speed})
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        rid = None
        try:
            req = json.loads(line)
            rid = req.get("id")
            if req.get("quit"):
                break
            emit(dict(handle(engine, req), id=rid, ok=True))
        except Exception as e:
            emit({"id": rid, "ok": False, "error": str(e)[:300]})
    return 0

if __name__ == "__main__":
    sys.exit(main())
