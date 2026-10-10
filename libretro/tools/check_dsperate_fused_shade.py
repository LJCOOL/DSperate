#!/usr/bin/env python3
"""Compare exact raster output with opaque shade fusion enabled and disabled."""
import os
import pathlib
import subprocess
import sys
binary = str(pathlib.Path(sys.argv[1]).resolve()) if len(sys.argv) > 1 else str(pathlib.Path(__file__).resolve().parents[1] / 'src/runner/dsperate/build/host/dsperate_rasterization_test')
for workers in ['0','1','2','3']:
 for fused in ['0','1']:
  subprocess.run([binary],env=dict(os.environ,DS_R3D_THREADS=workers,DS_R3D_FUSED=fused),check=True)
for bins in ['8','4']:
 results=[]
 for fused in ['0','1']:
  results.append(subprocess.check_output([binary,'--hashes'],env=dict(os.environ,DS_R3D_THREADS='1',DS_R3D_BINS=bins,DS_R3D_FUSED=fused)))
 if results[0] != results[1]:
  open('/tmp/argon-shade-reference-hashes.txt','wb').write(results[0])
  open('/tmp/argon-shade-fused-hashes.txt','wb').write(results[1])
  raise SystemExit('fused pixel mismatch, see /tmp/argon-shade-*-hashes.txt')
 print(f'bins={bins}: {len(results[0].splitlines())} extended image hashes match',flush=True)
print('raster golden tests pass with 0/1/2/3 workers, fusion on and off',flush=True)
