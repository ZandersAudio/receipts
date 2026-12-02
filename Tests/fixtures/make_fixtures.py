import gzip
import io
import math
import os
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


class Noise:
    def __init__(self, seed):
        self.state = seed

    def next(self):
        self.state = (self.state * 1103515245 + 12345) & 0x7FFFFFFF
        return self.state / 0x3FFFFFFF - 1.0


def kick(sr, seconds=0.6):
    out, phase = [], 0.0
    for n in range(int(sr * seconds)):
        t = n / sr
        f = 50.0 + 120.0 * math.exp(-t / 0.04)
        phase += 2 * math.pi * f / sr
        out.append(0.9 * math.exp(-t / 0.25) * math.sin(phase))
    return out


def snare(sr, seconds=0.4):
    noise, out, hp, prev = Noise(7), [], 0.0, 0.0
    for n in range(int(sr * seconds)):
        t = n / sr
        x = noise.next()
        hp = 0.95 * (hp + x - prev)
        prev = x
        body = math.exp(-t / 0.08) * (0.5 * math.sin(2 * math.pi * 180 * t) + 0.3 * math.sin(2 * math.pi * 330 * t))
        out.append(0.8 * (body + 0.6 * math.exp(-t / 0.12) * hp))
    return out


def hat(sr, seconds=0.15):
    noise, out, prev, hp = Noise(11), [], 0.0, 0.0
    for n in range(int(sr * seconds)):
        x = noise.next()
        hp = 0.7 * (hp + x - prev)
        prev = x
        out.append(0.5 * math.exp(-(n / sr) / 0.03) * hp)
    return out


def pad(sr, seconds=1.5):
    out = []
    for n in range(int(sr * seconds)):
        t = n / sr
        env = min(1.0, t / 0.2) * min(1.0, (seconds - t) / 0.3)
        am = 0.75 + 0.25 * math.sin(2 * math.pi * 2.0 * t)
        s = sum(math.sin(2 * math.pi * f * t) for f in (220.0, 277.18, 329.63)) / 3
        out.append(0.7 * env * am * s)
    return out


def tom(sr, seconds=0.5):
    out, phase = [], 0.0
    for n in range(int(sr * seconds)):
        t = n / sr
        phase += 2 * math.pi * (120.0 + 40.0 * math.exp(-t / 0.05)) / sr
        out.append(0.8 * math.exp(-t / 0.15) * math.sin(phase))
    return out


def vox(sr, seconds=1.0):
    out, phase = [], 0.0
    for n in range(int(sr * seconds)):
        t = n / sr
        f = 150.0 * (1 + 0.02 * math.sin(2 * math.pi * 5.5 * t))
        phase += f / sr
        saw = 2.0 * (phase - math.floor(phase + 0.5))
        env = min(1.0, t / 0.05) * min(1.0, (seconds - t) / 0.1)
        out.append(0.5 * env * (saw + 0.4 * math.sin(2 * math.pi * 700 * t) * saw))
    return out


def resample(x, src, dst, taps=24):
    ratio = dst / src
    cutoff = min(1.0, ratio)
    out = []
    for m in range(int(len(x) * ratio)):
        centre = m / ratio
        lo = int(math.floor(centre)) - taps + 1
        acc = 0.0
        for k in range(lo, lo + 2 * taps):
            if 0 <= k < len(x):
                d = centre - k
                w = 0.5 + 0.5 * math.cos(math.pi * d / taps) if abs(d) < taps else 0.0
                s = cutoff * (math.sin(math.pi * cutoff * d) / (math.pi * cutoff * d) if d != 0 else 1.0)
                acc += x[k] * s * w
        out.append(acc)
    return out


def info_chunk(info):
    body = b"INFO"
    for tag, text in info:
        data = text.encode("utf-8") + b"\0"
        if len(data) % 2:
            data += b"\0"
        body += tag.encode() + struct.pack("<I", len(text.encode("utf-8")) + 1) + data
    return b"LIST" + struct.pack("<I", len(body)) + body


def pcm_bytes(samples, bits, big_endian=False):
    out = bytearray()
    scale = (1 << (bits - 1)) - 1
    for s in samples:
        v = max(-scale - 1, min(scale, int(round(max(-1.0, min(1.0, s)) * scale))))
        b = (v & ((1 << bits) - 1)).to_bytes(bits // 8, "little")
        out += b[::-1] if big_endian else b
    return bytes(out)


def write_wav(path, channels_data, sr, bits=16, info=()):
    frames = len(channels_data[0])
    inter = [channels_data[c][i] for i in range(frames) for c in range(len(channels_data))]
    data = pcm_bytes(inter, bits)
    ch = len(channels_data)
    fmt = struct.pack("<HHIIHH", 1, ch, sr, sr * ch * bits // 8, ch * bits // 8, bits)
    body = b"WAVE" + b"fmt " + struct.pack("<I", 16) + fmt
    if info:
        body += info_chunk(info)
    body += b"data" + struct.pack("<I", len(data)) + data + (b"\0" if len(data) % 2 else b"")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", len(body)) + body)


def extended(value):
    exponent = 16383 + 63
    mantissa = int(value)
    while mantissa and not (mantissa & (1 << 63)):
        mantissa <<= 1
        exponent -= 1
    return struct.pack(">HQ", exponent, mantissa)


def write_aiff(path, samples, sr, bits=24, name=""):
    data = pcm_bytes(samples, bits, big_endian=True)
    comm = struct.pack(">hIh", 1, len(samples), bits) + extended(sr)
    body = b"AIFF" + b"COMM" + struct.pack(">I", len(comm)) + comm
    if name:
        n = name.encode()
        body += b"NAME" + struct.pack(">I", len(n)) + n + (b"\0" if len(n) % 2 else b"")
    ssnd = struct.pack(">II", 0, 0) + data
    body += b"SSND" + struct.pack(">I", len(ssnd)) + ssnd
    with open(path, "wb") as f:
        f.write(b"FORM" + struct.pack(">I", len(body)) + body)


def file_ref_live12(relative, absolute):
    return f"""<SampleRef><FileRef>
<RelativePathType Value="3" />
<RelativePath Value="{relative}" />
<Path Value="{absolute}" />
<Type Value="1" />
<LivePackName Value="" />
<LivePackId Value="" />
<OriginalFileSize Value="0" />
<OriginalCrc Value="0" />
</FileRef><LastModDate Value="0" /></SampleRef>"""


def file_ref_live10(dirs, name):
    elements = "".join(f'<RelativePathElement Id="{i}" Dir="{d}" />' for i, d in enumerate(dirs))
    return f"""<SampleRef><FileRef>
<HasRelativePath Value="true" />
<RelativePathType Value="3" />
<RelativePath>{elements}</RelativePath>
<Name Value="{name}" />
<Type Value="1" />
<SearchHint><PathHint><RelativePathElement Id="0" Dir="Users" /><RelativePathElement Id="1" Dir="nobody" /></PathHint></SearchHint>
</FileRef></SampleRef>"""


def main():
    lib = os.path.join(HERE, "library")
    proj = os.path.join(HERE, "projects", "Demo Song Project")
    for d in (lib, os.path.join(HERE, "projects")):
        shutil.rmtree(d, ignore_errors=True)

    sr = 44100
    k = kick(sr)
    sn = snare(sr)
    acme = os.path.join(lib, "Acme Drums")
    write_wav(os.path.join(acme, "Kick 01.wav"), [k], sr, 16,
              [("INAM", "Kick 01"), ("IART", "Acme Audio"), ("ICOP", "(c) Acme Audio")])
    write_wav(os.path.join(acme, "Snare 01.wav"), [sn, [0.9 * s for s in sn]], sr, 16, [("INAM", "Snare 01")])
    write_wav(os.path.join(acme, "Hats", "Hat Closed.wav"), [hat(sr)], sr, 16)
    with open(os.path.join(acme, "Licence.txt"), "w", newline="\n") as f:
        f.write("Acme Drums licence\n\nAll sounds in this pack are 100% royalty-free for use in your music.\n"
                "You may not resell or redistribute the samples on their own.\n")

    nova = os.path.join(lib, "Nova Sounds - Night Loops")
    os.makedirs(nova, exist_ok=True)
    write_aiff(os.path.join(nova, "Pad Loop 90.aif"), pad(sr), sr, 24, "Pad Loop 90")
    with open(os.path.join(nova, "EULA.html"), "w", newline="\n") as f:
        f.write("<html><body><h1>Night Loops EULA</h1><p>These loops are licensed royalty free for "
                "commercial releases.</p></body></html>\n")

    write_wav(os.path.join(lib, "Loose Hit.wav"), [tom(sr)], sr, 16)

    imported = os.path.join(proj, "Samples", "Imported")
    os.makedirs(imported, exist_ok=True)
    shutil.copyfile(os.path.join(acme, "Kick 01.wav"), os.path.join(imported, "Kick 01.wav"))

    resampled = resample(sn, 44100, 48000)
    lead = [0.0] * int(0.02 * 48000)
    left = lead + [0.7 * s for s in resampled]
    right = lead + [0.63 * s for s in resampled]
    write_wav(os.path.join(proj, "Samples", "Processed", "Consolidate", "Snare re-export.wav"), [left, right], 48000, 24)

    write_wav(os.path.join(proj, "Samples", "Recorded", "Vox Take 1.wav"), [vox(sr)], sr, 16)

    refs = [
        file_ref_live12("Samples/Imported/Kick 01.wav", "/Users/nobody/Music/Demo Song Project/Samples/Imported/Kick 01.wav"),
        file_ref_live12("Samples/Processed/Consolidate/Snare re-export.wav",
                        "/Users/nobody/Music/Demo Song Project/Samples/Processed/Consolidate/Snare re-export.wav"),
        file_ref_live10(["Samples", "Recorded"], "Vox Take 1.wav"),
        file_ref_live12("Samples/Imported/Kick 01.wav", "/Users/nobody/Music/Demo Song Project/Samples/Imported/Kick 01.wav"),
        file_ref_live12("../Elsewhere/Gone &amp; Lost.wav", "/Users/nobody/Music/Elsewhere/Gone &amp; Lost.wav"),
        file_ref_live12("Presets/Audio Effects/Glue.adv", "/Users/nobody/Music/Demo Song Project/Presets/Audio Effects/Glue.adv"),
    ]
    xml = ('<?xml version="1.0" encoding="UTF-8"?>\n<Ableton MajorVersion="5" MinorVersion="12.0_12049" '
           'Creator="Ableton Live 12.1">\n<LiveSet><Tracks><AudioTrack><DeviceChain>\n'
           + "\n".join(refs) + "\n</DeviceChain></AudioTrack></Tracks></LiveSet>\n</Ableton>\n")
    buffer = io.BytesIO()
    with gzip.GzipFile(filename="", mode="wb", fileobj=buffer, mtime=0) as g:
        g.write(xml.encode("utf-8"))
    with open(os.path.join(proj, "Demo Song.als"), "wb") as f:
        f.write(buffer.getvalue())
    return 0


if __name__ == "__main__":
    sys.exit(main())
