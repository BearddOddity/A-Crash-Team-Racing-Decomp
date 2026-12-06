# Notice of AI assistance

This fork of [CTR-tools/ctr-native](https://github.com/CTR-tools/ctr-native) is developed with AI assistance. This
notice says where AI is used, how its output is checked, and what is not checked.

## Where AI is used

| What | Written by | Checked by |
|---|---|---|
| The decompiled game C inherited from CTR-ModSDK and ctr-native | the CTR-tools community, by hand | the byte matching below, where it applies |
| This fork's PC work: the platform layer's additions, the launcher, tools, tests and docs | the maintainer, with Claude | the maintainer reviews and merges every pull request; `tools/check.py` (matching tests, the match lock, the native build and its tests) runs on each one |
| The last functions brought to a byte match | Claude, directed by the maintainer, with Revenant SDK's matching tools | the original PS1 compiler: same bytes as the retail exe, and a rebuilt exe that hashes the same as the disc's |
| Visual fixes (HD text, crack filling, 60 fps pictures and the like) | Claude, directed by the maintainer | before and after pictures taken from the running game on the maintainer's PC, reviewed by the maintainer |
| The README's pictures, badges and the AI ASSISTED label | Claude, from the maintainer's brief and picks | the maintainer |

## How byte-matched code gets in

A model never decides that it matched. A function counts only when the original compiler chain (GCC 2.8.1 and
maspsx) builds it to the retail executable's exact bytes, and the match lock in `tools/matching/` keeps it that way
on every change. Code that only looks right is never counted. A match is correct in the sense that it compiles to
the same bytes; that does not make its structure or names the same as Naughty Dog's source.

## What is not checked by a compiler

The PC-only work (the launcher, settings, HD text, the picture options) has no original to match. It is checked by
tests, sanitizers, replays and pictures of the running game, and every addition is opt-in: with all of it off, the
game plays as the original.

## What AI sees

Claude works on this repository's source, its tests and the output of the game run on the maintainer's PC. It is
never given the disc image or the retail executable, and no game file is ever committed.
