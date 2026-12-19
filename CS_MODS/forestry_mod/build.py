#!/usr/bin/env python3
"""Compile against the player's installed CS1 assemblies; no game files are distributed."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

root = Path(__file__).resolve().parent
parser = argparse.ArgumentParser()
parser.add_argument('--game', default='/mnt/Storage/SteamLibrary/steamapps/common/Cities_Skylines')
parser.add_argument('--workshop', default='/mnt/Storage/SteamLibrary/steamapps/workshop/content/255710')
parser.add_argument('--dotnet', default=shutil.which('dotnet') or '/opt/dotnet/dotnet')
args = parser.parse_args()
managed = Path(args.game) / 'Cities_Data/Managed'
workshop = Path(args.workshop)
harmony = workshop / '2040656402/CitiesHarmony.Harmony.dll'
api_candidates = sorted(workshop.glob('*/CitiesHarmony.API.dll'))
if not api_candidates or not harmony.is_file():
    raise SystemExit('Install Harmony 2 for Cities: Skylines first (Workshop 2040656402).')
api = api_candidates[0]
sdk_lines = subprocess.check_output([args.dotnet, '--list-sdks'], text=True).strip().splitlines()
sdk_line = sdk_lines[-1]
csc = Path(sdk_line.split('[', 1)[1].rstrip(']')) / sdk_line.split()[0] / 'Roslyn/bincore/csc.dll'
target = root / 'dist/ForestryRegrowth'
target.mkdir(parents=True, exist_ok=True)
references = [managed / name for name in ['mscorlib.dll', 'System.dll', 'System.Core.dll', 'System.Xml.dll',
              'UnityEngine.dll', 'ICities.dll', 'ColossalManaged.dll', 'Assembly-CSharp.dll']]
references += [harmony, api]
for reference in references:
    if not reference.is_file(): raise SystemExit('Missing reference: ' + str(reference))
command = [args.dotnet, str(csc), '-nologo', '-target:library', '-nostdlib+', '-langversion:7.3', '-optimize+',
           '-warnaserror+', '-out:' + str(target / 'ForestryRegrowth.dll')]
command += ['-r:' + str(path) for path in references]
command += [str(path) for path in sorted((root / 'src').glob('*.cs'))]
subprocess.run(command, check=True)
shutil.copy2(api, target / api.name)
for source, name in [(root / 'README.md', 'README.md'), (root / 'VALIDATION.md', 'VALIDATION.md'), (root / 'LICENSE', 'LICENSE.txt'),
                     (root / 'third-party/CitiesHarmony.LICENSE', 'CitiesHarmony.LICENSE.txt')]:
    if source.is_file(): shutil.copy2(source, target / name)
print('Built', target / 'ForestryRegrowth.dll')
