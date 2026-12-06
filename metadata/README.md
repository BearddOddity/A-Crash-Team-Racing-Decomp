# metadata/

What the byte-matching knows about the retail game, for the NTSC-U release (`retail/ntsc-u-926/`):

| File | What |
|---|---|
| `matching.json` | the matching manifest: the compiler chain (with hashes), sources and targets |
| `match_lock.json` | the lock: every function proven to match, checked on each commit |
| `remaining.json` | the game functions no matching target covers yet (`tools/matching/remaining.py` tries them) |
| `disc.json` | where each binary on the disc loads (the exe and its overlays) |
| `symbols/` | the retail executable's symbol addresses |

Hashes and addresses only: no game data is ever committed.
