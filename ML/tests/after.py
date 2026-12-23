"""Waits until so many MB of the card are free and calm, then runs a program:      python ML/tests/after.py MB program.py ..."""
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml.train import wait_for_card  # noqa: E402

wait_for_card(600, calm=6, need=int(sys.argv[1]))
sys.exit(subprocess.run([sys.executable, "-u", "-B", "-W", "ignore", *sys.argv[2:]]).returncode)
