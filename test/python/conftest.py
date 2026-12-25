import importlib.util
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]


def load(path: str):
    """Egy projektbeli .py fájl betöltése modulként (a setup.py és a scripts/ nem csomag)."""
    file = ROOT / path
    spec = importlib.util.spec_from_file_location(f"projekt_{file.stem}", file)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


@pytest.fixture
def root() -> Path:
    return ROOT
