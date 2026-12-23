"""Thin wrapper around the offline renderer `zygate_render`."""
from __future__ import annotations

import json
import os
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from scipy.io import wavfile

ROOT = Path(__file__).resolve().parents[3]
DEFAULT_EXE = ROOT / "build" / "release" / "Tools" / "zygate_render.exe"


@dataclass
class RenderResult:
    output: np.ndarray          # (channels, samples) float64, latency already removed
    raw_output: np.ndarray      # (channels, samples) as rendered (includes the latency)
    telemetry: np.ndarray       # (samples, columns) float32, on the sidechain time axis
    columns: list[str]
    meta: dict

    @property
    def latency(self) -> int:
        return int(self.meta.get("latency", 0))

    def column(self, name: str) -> np.ndarray:
        return self.telemetry[:, self.columns.index(name)].astype(np.float64)


def renderer_path() -> Path:
    exe = Path(os.environ.get("ZYGATE_RENDER", DEFAULT_EXE))
    if not exe.exists():
        raise FileNotFoundError(f"zygate_render not found at {exe}; build it with scripts/build.ps1")
    return exe


def render(proc: str, x: np.ndarray, fs: float, settings: dict | None = None, block: int | None = None,
           random_blocks: int | None = None, sidechain: np.ndarray | None = None,
           columns: list[str] | None = None, neural_model: Path | None = None) -> RenderResult:
    """Processes x (channels, samples) with processor `proc` ("zsca", "gate", "expander",
    "limiter-simple", "limiter-lookahead") and returns the latency-compensated output and telemetry."""
    settings = settings or {}
    x = np.atleast_2d(x)
    with tempfile.TemporaryDirectory(prefix="zg_render_") as tmp:
        tmp = Path(tmp)
        src, dst, tel = tmp / "in.wav", tmp / "out.wav", tmp / "tel.npy"
        wavfile.write(src, int(round(fs)), np.ascontiguousarray(x.T.astype(np.float32)))
        cmd = [str(renderer_path()), "--in", str(src), "--out", str(dst), "--proc", proc, "--telemetry", str(tel)]
        if sidechain is not None:
            key = tmp / "key.wav"
            wavfile.write(key, int(round(fs)), np.ascontiguousarray(np.atleast_2d(sidechain).T.astype(np.float32)))
            cmd += ["--sidechain", str(key)]
        if neural_model is not None:
            cmd += ["--neural-model", str(neural_model)]
        for k, v in settings.items():
            cmd += ["--set", f"{k}={v}"]
        if columns and proc == "zsca":
            cmd += ["--tel-columns", ",".join(columns)]
        if random_blocks is not None:
            cmd += ["--random-blocks", str(random_blocks)]
        elif block is not None:
            cmd += ["--block", str(block)]
        done = subprocess.run(cmd, capture_output=True, text=True)
        if done.returncode != 0:
            raise RuntimeError(f"zygate_render failed ({done.returncode}): {done.stderr.strip()}")
        _, y = wavfile.read(dst)
        y = np.atleast_2d(y.astype(np.float64))
        y = y.T if y.shape[0] != x.shape[0] else y
        meta = json.loads((tmp / "tel.npy.json").read_text())
        telemetry = np.load(tel)
    lat = int(meta.get("latency", 0))
    aligned = np.zeros_like(y)
    if lat > 0:
        aligned[:, :-lat] = y[:, lat:]
    else:
        aligned = y.copy()
    return RenderResult(output=aligned, raw_output=y, telemetry=telemetry, columns=meta["columns"], meta=meta)
