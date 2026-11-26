#!/usr/bin/env python3
"""Direct CLI entrypoint for uefiseven-iso-integrator (no pip install required)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "src"))

from uefiseven_iso.cli import main

if __name__ == "__main__":
    sys.exit(main())
