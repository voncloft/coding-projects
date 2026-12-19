#!/usr/bin/env python3
"""Install locally, backing up any previous version outside the game's Mods directory."""
import argparse
import datetime
import os
from pathlib import Path
import shutil
import sys

root = Path(__file__).resolve().parent
if sys.platform == 'win32':
    data = Path(os.environ['LOCALAPPDATA']) / 'Colossal Order/Cities_Skylines'
elif sys.platform == 'darwin':
    data = Path.home() / 'Library/Application Support/Colossal Order/Cities_Skylines'
else:
    data = Path(os.environ.get('XDG_DATA_HOME', str(Path.home() / '.local/share'))) / 'Colossal Order/Cities_Skylines'
parser = argparse.ArgumentParser()
parser.add_argument('--data-dir', type=Path, default=data)
args = parser.parse_args()
source = root / 'ForestryRegrowth'
if not (source / 'ForestryRegrowth.dll').is_file():
    source = root / 'dist/ForestryRegrowth'
if not (source / 'ForestryRegrowth.dll').is_file():
    raise SystemExit('Compiled mod missing. Run build.py first, or use the binary package.')
destination = args.data_dir / 'Addons/Mods/ForestryRegrowth'
if destination.exists():
    backup = args.data_dir / 'ForestryRegrowthBackups' / datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    backup.parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(destination, backup)
    print('Previous version backed up:', backup)
destination.mkdir(parents=True, exist_ok=True)
for name in ('ForestryRegrowth.dll', 'CitiesHarmony.API.dll', 'README.md', 'VALIDATION.md', 'LICENSE.txt', 'CitiesHarmony.LICENSE.txt'):
    if (source / name).is_file(): shutil.copy2(source / name, destination / name)
print('Installed:', destination)
print('Enable Forestry Regrowth in Content Manager > Mods. Harmony 2 must be installed.')
