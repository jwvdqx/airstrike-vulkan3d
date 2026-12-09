#!/usr/bin/env python3
"""Replay a validated ASVK/ASVS pair locally; never upload game data."""
import argparse
import collections
import hashlib
import json
import pathlib
import struct
import subprocess
import sys

def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()

def capture_info(path):
    # Called only after the C++ inspector accepts the entire capture.
    with path.open("rb") as f:
        magic, version, header, w, h, nv, ni, nm, flags = struct.unpack("<8s8I", f.read(40))
        if magic != b"ASVKFRM\0" or version != 1 or header != 232:
            raise ValueError("unsupported capture")
        f.seek(header + nv * 24 + ni * 4)
        queues, models, textures = collections.Counter(), collections.Counter(), collections.Counter()
        for _ in range(nm):
            queue, flags, blend, model_id, texture_id, *rest = struct.unpack("<5I16f128s128s", f.read(340))
            queues[str(queue)] += 1
            models[rest[-2].split(b"\0", 1)[0].decode("utf-8", "replace")] += 1
            textures[rest[-1].split(b"\0", 1)[0].decode("utf-8", "replace")] += 1
    return dict(width=w, height=h, terrain_vertices=nv, strip_indices=ni, model_calls=nm,
                queues=dict(queues), models=dict(models), textures=dict(textures))

def scene_info(path):
    with path.open("rb") as f:
        magic, version, nv, ni, layers, size, mips = struct.unpack("<8s6I", f.read(32))
    return dict(version=version, vertices=nv, triangles=ni//3, layers=layers,
                texture_size=size, mip_levels=mips)

def ppm(path):
    # Renderer emits P6, a single size line and 8-bit RGB, without comments.
    with path.open("rb") as f:
        if f.readline(64).strip() != b"P6":
            raise ValueError("expected binary P6 PPM")
        w, h = map(int, f.readline(64).split())
        if not (0 < w <= 8192 and 0 < h <= 8192) or f.readline(64).strip() != b"255":
            raise ValueError("invalid PPM dimensions or channel range")
        data = f.read(w*h*3+1)
        if len(data) != w*h*3:
            raise ValueError("truncated or oversized PPM")
        return w, h, data

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--build", type=pathlib.Path, required=True)
    p.add_argument("--frame", type=pathlib.Path, required=True)
    p.add_argument("--scene", type=pathlib.Path)
    p.add_argument("--terrain-only", action="store_true", help="explicitly allow incomplete untextured terrain replay")
    p.add_argument("--out", type=pathlib.Path, required=True, help="new output directory outside tracked source")
    p.add_argument("--reference", type=pathlib.Path, help="optional same-size P6 reference")
    p.add_argument("--max-mae", type=float, help="maximum mean absolute RGB difference (0..255)")
    a = p.parse_args()
    if bool(a.scene) == a.terrain_only:
        p.error("choose exactly one of --scene or --terrain-only")
    if a.max_mae is not None and (a.reference is None or not 0 <= a.max_mae <= 255):
        p.error("--max-mae requires a reference and a value in [0,255]")
    a.out.mkdir(parents=True, exist_ok=False)
    report = {"status": "failed", "terrain_only": a.terrain_only}
    def run(name, args):
        proc = subprocess.run([str(x) for x in args], stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, errors="replace", timeout=180)
        (a.out / (name + ".log")).write_text(proc.stdout, encoding="utf-8")
        if proc.returncode or "Validation Error" in proc.stdout or "VUID-" in proc.stdout:
            raise RuntimeError(name + " failed; see log")
    def binary(name):
        return (a.build / (name + (".exe" if sys.platform == "win32" else ""))).resolve()
    try:
        run("frame", [binary("asvk-inspect"), a.frame.resolve()])
        report["frame"] = capture_info(a.frame)
        report["frame"]["sha256"] = sha(a.frame)
        if a.scene:
            run("scene", [binary("asvk-scene-inspect"), a.scene.resolve()])
            report["scene"] = scene_info(a.scene)
            report["scene"]["sha256"] = sha(a.scene)
        image = a.out / "replay.ppm"
        args = [binary("asvk-render"), a.frame.resolve(), (a.build/"terrain.vert.spv").resolve(),
                (a.build/"terrain.frag.spv").resolve(), image.resolve()]
        if a.scene:
            args.append(a.scene.resolve())
        run("render", args)
        w, h, data = ppm(image)
        report["image"] = dict(width=w, height=h, sha256=sha(image))
        if a.reference:
            rw, rh, ref = ppm(a.reference)
            if (w,h) != (rw,rh):
                raise ValueError("reference image dimensions differ")
            mae = sum(abs(x-y) for x,y in zip(data,ref))/len(data)
            report["reference"] = dict(sha256=sha(a.reference), mean_absolute_rgb_error=mae)
            if a.max_mae is not None and mae > a.max_mae:
                raise ValueError("reference comparison exceeds threshold")
        report["status"] = "passed"
    except (OSError, ValueError, RuntimeError, struct.error, subprocess.TimeoutExpired) as exc:
        report["error"] = str(exc)
        print(str(exc), file=sys.stderr)
    finally:
        (a.out/"report.json").write_text(json.dumps(report, indent=2)+"\n", encoding="utf-8")
    return 0 if report["status"] == "passed" else 1

if __name__ == "__main__":
    sys.exit(main())
