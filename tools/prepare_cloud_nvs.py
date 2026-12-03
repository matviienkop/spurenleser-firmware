#!/usr/bin/env python3
"""Convert private tracker-admin JSON to an external factory NVS seed."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument('credentials', type=Path)
parser.add_argument('--idf', type=Path, default=Path(os.environ.get('IDF_PATH', str(Path.home() / '.esp-idf'))))
args = parser.parse_args()
source = args.credentials.expanduser().resolve()
workspace = Path(__file__).resolve().parents[2]
if source.is_relative_to(workspace):
    parser.error('Credentials and generated NVS must be outside the source workspace')
private = json.loads(source.read_text())
if not private['device_token'].startswith('dev_'):
    parser.error('Expected tracker-admin credentials')
seed = source.with_suffix('.nvs.csv')
image = source.with_suffix('.nvs.bin')
if seed.exists() or image.exists():
    parser.error('Refusing to overwrite an existing NVS seed or image')
os.umask(0o077)
with seed.open('x') as stream:
    writer = csv.writer(stream)
    writer.writerow(['key', 'type', 'encoding', 'value'])
    writer.writerow(['cloud', 'namespace', '', ''])
    writer.writerow(['device_token', 'data', 'string', private['device_token']])
    writer.writerow(['claim_key', 'data', 'hex2bin', hashlib.sha256(private['device_token'].encode()).hexdigest()])
subprocess.run([sys.executable, str(args.idf / 'components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py'), 'generate', str(seed), str(image), '0x6000'], check=True)
image.chmod(0o600)
print('Private factory NVS ready. Flash at 0x9000 only when provisioning a clean device.')
