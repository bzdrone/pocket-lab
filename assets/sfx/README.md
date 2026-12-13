# Sound effects

Synthesized one-shot sound effects copied from [video-toolkit](https://github.com/bzdrone/video-toolkit). Re-render at the source and copy again when the audio changes, then update this file. (`engine-loop.wav` from the same pack is deferred to a second pass on looping engine audio.)

## Source and license

- **Kind:** code-rendered (synthesized in TypeScript DSP code; no generative model or external samples).
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit), commit `9661616dce3219f5c61e31260c4610b971360b0b`, sound pack `sounds/2026-12-08-town-sweep-sfx` (`npm run sfx -- town-sweep-sfx`).
- **Format:** `44100 Hz`, `16-bit signed PCM WAV`, `mono`.
- **License:** [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) (author's own work, credit `bzdrone`, link to `video-toolkit` and the license, indicate changes; synthesized from `video-toolkit`'s MIT DSP code).

## Files

| File | Length | Suggested gain | Trigger | SHA-256 |
|---|---:|---:|---|---|
| `player-shot.wav` | 0.30 s | 0.30 | Player tank firing | `f5da83207349ee259ec7ec06b9c1006428428a2b99b894d42ac787ba0ea6880e` |
| `enemy-shot.wav` | 0.45 s | 0.40 | Enemy vehicle firing | `2d5daf979bc8150aeafe747b2e399e7f9e69a3fc98e37182b86694f9f85dfd6f` |
| `armour-hit.wav` | 0.35 s | 0.25 | Shell damaging an enemy vehicle | `e07fee2bbb81455f19e58595518a252ef47861f311e33d60b17c635e79db3e98` |
| `shield-hit.wav` | 0.40 s | 0.45 | Player tank taking non-lethal damage | `ae20467259beaf588ffbf051a01906f78e9ddc41abdbb2440cd9eb595652f759` |
| `item-get.wav` | 0.70 s | 0.55 | Collecting a pickup or powerup | `2de8ef7a95f595ecb17549ecd0180dd856df05d152033dd6fe5b1af0e42923cc` |
| `item-spawn.wav` | 0.60 s | 0.30 | Reserved for item appearance; not yet triggered | `c3ce1164c0e5bf0cf84404dd8fbcd74ea0351443f5f149484fd7b7cf3b036baa` |
| `warning.wav` | 0.50 s | 0.35 | Incoming enemy wave start or first entry through the Halberd Field gate | `464d559845f15514f8e63347683a3e01c203152b58ee9682bc6f0c92b407bb95` |
| `boom.wav` | 1.80 s | 0.70 | Buggy destroyed | `0a6cf173a47bc659ae7e7de20c83b5d6a7b948160246d5dffa35c7ccae74e99f` |
| `big-boom.wav` | 2.40 s | 0.85 | Tank destroyed | `18df0c4f0d9d65a6d2475c2d1adf941e45f38718e021f49312af277ee6c98832` |

See [Wheels Up](wheels-up/) for its separate pack, playback gains and checksums.
