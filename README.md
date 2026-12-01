# POCKET CATULATOR (apps/cats)

> **Just want to use it? You don't need anything on this page.**
> Go to **[https://type-two.github.io/pocket-catulator-fm/](https://type-two.github.io/pocket-catulator-fm/)**: play it in your browser, or plug in your FM-1 and press Install (Chrome or Edge).
> We recommend having M-VAVE's firmware 016 on the FM-1 first: that is what this was tested over.
> The same page puts M-VAVE's own firmware back whenever you like. Everything below is for people who want the code.

A firmware for the M-VAVE FM-1 that only makes cat noises, with a drawn cat that reacts to what is played. Every
control is something from a cat's world: food, where you scratch it, things on a shelf, the room it is in. The
player never sees a synth word; `docs/MANUAL.md` says what each control really does. A cat can be one of seven
breeds, each with its own voice, look and temper.

It was called MOGGY while it was being made (renamed POCKET CATULATOR on 2026-12-01); "moggy" is now the plain
breed. The saved cats' magic is still `MOG1`, so nothing saved is lost. Started as a copy of `apps/starter`
(fm1-base's template, MPL-2.0, Charles Vestal).

**Where it stands (2026-12-01):** the build of 2026-11-30 (package FM-1_3500, before the breeds) was installed on
a real FM-1 and works; its owner has heard it. **This version, with the breeds and the new name, has not run on a
real FM-1, and nobody has listened to the six new breeds.** It builds for the chip, passes its simulator checks, and
its package boots and sounds in the chip emulator on both flash chips. Everything below about the sound is a
measurement of a rendered WAV, not a judgement by ear.

## Files

| File | What |
| --- | --- |
| `cat_engine.c`, `cat_engine.h` | The sound, its own `-O2` unit: the voice model, the six voices, the crashes, the shelf's effects, the room. No platform calls. |
| `app.c`, `app.h` | The eight cats and their store, the controls, MIDI, PLAY's sequence, and all the drawing. |
| `fm1.toml`, `words.tsv` | Build settings (`id_prefix = "FM-1_35"`), the screen reader's words. |
| `tests/basic.txt` `food.txt` `scratch.txt` `shelf.txt` `room.txt` `cats.txt` | Simulator checks of the moggy: 263 expectations (400 with the three scripts below). `cats.txt` covers saving across a restart. |
| `tests/breeds.txt` | The breeds: each one's miaow against the moggy's, its red line, its pushes, its appetite, and that a breed is saved. |
| `tests/keep.txt`, `tests/unit-3500.flash` | Cats saved by the build before the breeds still load, each a moggy. The flash image was written by that build in the simulator. |
| `tests/sounds.txt` | Renders every moggy sound to a WAV (`build/host/*.wav`). |
| `tests/breedsong.txt` | The same phrase on each breed in turn, into `build/host/breeds.wav`, to listen to. |
| `tests/screens.txt` | The guide's 80 pictures (`docs/img/`). Not run by `build.sh`. |
| `tools/measure.py` | Measures the WAVs: pitch over time, energy bands, purr rate, hiss band, crash timing, room tails. |
| `tools/emu_load.sh` | Runs the package in the chip emulator and prints the share of time spent in interrupts. |
| `docs/MANUAL.md`, `docs/img/`, `docs/guide.html` | The user guide, its pictures, and the one-file version (`uv run tools/guide.py cats`). |

## Build and check

From the repository's top:

```sh
./build.sh cats            # the package: apps/cats/build/catulator-usb.fwsc
./build.sh cats host       # the Mac simulator and its checks
tools/emu.sh cats 12500 '2500-4200:n7,2500-4200:n11,2500-4200:n14,2500-4200:n19,4500:LFO,5000:ALGO:+1,5300:SCL,5600-6400:n19,8600:K1:+1,8900-10400:n7,10600:LFO,10900:ALGO:+5,11200:midi:904564,11900:midi:804500' 300,5200,6000,9800,12300
apps/cats/build/host/catulator_host apps/cats/tests/screens.txt apps/cats/docs/img  # the screenshots again (then tools/shrink.py cats)
uv run --with numpy --with scipy apps/cats/tools/measure.py apps/cats/build/host     # the measurements
```

The emulator calls the SEL button `SCL`. `build.sh` prints one line per script; to see which expectation failed, run
`apps/cats/build/host/catulator_host apps/cats/tests/NAME.txt apps/cats/build/host | grep FAIL`.

## How real cats make these sounds, and what the engine does

Sources read for this (the two papers were read in full for their tables; the rest are cited from memory of the
literature and from the first two papers' own reviews, and are marked so):

- **Nicastro 2004**, "Perceptual and acoustic evidence for species-level differences in meow vocalizations by
  domestic cats (*Felis catus*) and African wild cats (*Felis silvestris lybica*)", *J. Comparative Psychology*
  118(3). Table 3, domestic cat miaows: duration **0.84 s** (s.e. 0.08), mean pitch **609 Hz**, highest pitch
  **880 Hz**, first resonance **1458 Hz**, second **3053 Hz**. It defines a miaow as a voiced call with "a generally
  arched pitch profile" and resonance shifts that give "a diphthong-like vowel quality".
- **Schötz & Eklund 2011**, "A comparative acoustic analysis of purring in four cats", *Fonetik 2011*. Purr pulse
  rates of **20.9 to 27.2 a second** breathing out and **23.0 to 26.1** breathing in; phases of **0.48 to 0.82 s**
  on average per cat (extremes 0.27 to 1.04 s); **13 to 21 pulses** a phase; the two phases within **0 to 6 dB** of
  each other. It quotes Frazer Sissom, Rice & Peters 1991 (26.5 a second), Eklund, Peters & Duthie 2010 (22.6) and
  Remmers & Gautier 1972 (0.73 s out, 0.69 s in).
- From memory, not re-read: Moelk 1944 (the classic sorting of cat calls into murmurs made with the mouth shut,
  vowel calls made as the mouth opens and closes, and strained calls: growl, hiss, spit); McComb et al. 2009, "The
  cry embedded within the purr", *Current Biology* 19(13) (a soliciting purr carries a voiced cry; the figure of
  220 to 520 Hz for it is from memory); Schötz, van de Weijer & Eklund 2019, "Melody matters" (miaow pitch tends to
  rise in friendly contexts and fall in distress); Herbst et al. 2023, *Current Biology* (a purr is ordinary
  flow-driven vocal fold vibration at a very low rate, helped by pads in the folds); Schötz 2013 on chirp and
  chatter.
- **Not found:** published band measurements for hisses, growls, chirps and trills. Their numbers in the engine
  (a hiss's bands from about 2 kHz up, a growl near 90 Hz with a 23 Hz rumble, a trill rolled about 25 times a
  second) are engineering guesses, and are labelled as such in the table below.

The engine is one small source-filter voice model for every call (`cat_engine.c`):

- **Source:** a glottal pulse train (the flow's slope: a parabola while the throat is open, a step at its closing,
  band-limited so a kitten's pitch does not alias) plus breath noise that is let through as the throat opens. How
  long the throat stays open, the tilt, the pulse-to-pulse jitter and shimmer and an octave-below are set by the
  tins, by who is eating and by how hard the key lands.
- **Filter:** three resonances that move, plus a little of the unfiltered voice. A miaow walks four mouth shapes,
  "m, ee, ah, oo"; "ah" is set to Nicastro's 1458 and 3053 Hz, and a kitten's or a tom's are scaled by 1.3 or 0.8.
- **Purr:** the same pulse train slowed to about 25 a second, with a breath that alternates in and out phases of
  about 0.6 s; the chest resonance is tuned to the key.
- **Hiss and spit:** noise alone into three bands. **Growl:** the voice two octaves down, rough, with a rumble.
- Then the shelf's five effects, the crashes (decaying sine partials and noise), and the room (comb filters, a
  comb-and-allpass reverb, low-passes).

## Measurements

From `tools/measure.py` on the simulator's WAVs (`tests/sounds.txt`; BISCUIT as it comes, MASTER full).

| Sound | Measured | Real cats | How cat-like, by this measure |
| --- | --- | --- | --- |
| Miaow, C5 held 0.7 s | 0.98 s long. Pitch 441 Hz at the start, 531 at its highest, 523.8 in the middle (the key is 523.3: +2 cents), 449 at the end. Energy in the lower band centred at 595 Hz, then 1148, 1427, 1402, then 862; upper band about 3350 Hz. | 0.84 s; arched pitch, mean 609 Hz, highest 880; resonances 1458 and 3053 Hz in the middle; a diphthong. | Close on length, arch and the middle resonances. The pitch is the key's, so it is only cat-like where a cat sings (about A4 to A5 for a house cat). The arch is 3 semitones; a real one is often wider. |
| Miaow, a 40 ms tap | 0.57 s, the same arch and mouth movement, smaller. | Short miaows exist ("fraction of a second"). | Plausible. |
| Miaow, kitten / big tom | Kitten 1046 Hz with the lower band at 2061 Hz; tom 262 Hz with it at 1117 Hz; both within 1 cent of the key's octave. | Kittens are higher; no numbers read. | Unchecked against data. |
| Purr, C4 held 6 s | 21.7 to 23.2 pulses a second (median 22.5). Phases of 0.61 to 0.80 s. Alternate phases 1.9 dB apart. Half the energy below 116 Hz, 90 % below 843 Hz. | 20.9 to 27.2 pulses a second; phases 0.48 to 0.82 s; 0 to 6 dB apart. | Inside the published ranges on all three. The spectrum is unchecked, and most of it is too low for the FM-1's own speaker: on the speaker it will be mainly the upper buzz. |
| Asking (purr with a cry) | 22.6 to 24.0 pulses a second; a cry at 347 Hz (the key: 349). | A cry of a few hundred Hz inside the purr (from memory). | Plausible; not checked against the paper. |
| Hiss | No pitch (periodicity 0.17, where a voice is above 0.8). 10 % of the energy below 2.4 kHz, half below 5.5 kHz, 90 % below 8.6 kHz. Loudest 0.15 s in. | Voiceless noise; no band data found. | It is noise in a high band, as designed. Whether the band is right is a guess. |
| Spit | A burst 16 ms in, 10 dB over the hiss that follows; a second burst (the bite) on letting go, 8 dB over it. | An explosive start; no data found. | A guess. |
| Growl | 87.5 Hz (two octaves under the key), loudness rumbling 22 times a second. | Low and harsh; no data read. | A guess. |
| Chirp | 0.22 s, rising from 418 Hz to the key. | Short and rising (from memory). | Plausible. |
| Trill | Rises from 392 Hz to the key in 0.3 s, rolled 28 times a second, lifts to 545 Hz at the end. | A rolled, rising murmur (from memory). | Plausible. |
| Chatter | 9.4 short calls a second near the key. | Rapid jaw movement at prey; no rate read. | A guess. |
| Yowl | 2.7 s; climbs from 236 Hz to the key (349) and falls to 218. | Long, low, wailing. | Plausible. |
| The five crashes | Each lands 0.38 to 0.42 s after it leaves the shelf (a fall of about 0.8 m). Half the crash's energy below: plant 110 Hz, phone 725 Hz, mug 1.1 kHz, keys 3.2 kHz, glass 4.6 kHz. | | Ordered as the materials would be. Not modelled on recordings. |
| Rooms | Bathroom: the tail falls 60 dB in 1.18 s. Hallway: 2.14 s. Lap, box, duvet: no tail. Duvet and a shut door: 7 and 10 dB quieter, the energy an octave lower. | | As designed. |

## The breeds

A breed (`cat_engine.c` `BREED`, `TEMPER`; `app.c` `LOOK`) is a layer on top of who is eating. It never shifts the
pitch: every breed sings the key. It is one byte of the saved cat, the byte that was a spare zero before, so a cat
saved by the earlier build is a moggy (`tests/keep.txt`). The moggy's numbers are all 1 or 0: the 27 WAVs of
`tests/sounds.txt` are the same, byte for byte, as the build of 2026-11-30 made them.

Picked on the ROOM screen with knob A; the name is shown there and, small, beside the cat's name on every screen.

| Breed | Voice | Temper | Look |
| --- | --- | --- | --- |
| MOGGY | As before. | Red line 8, 4 pushes, 8 spoonfuls fill it. | As before. |
| SIAMESE | Formants 8 % up, nasal, pressed, loud, 45 % slower, deeper pitch contour, more vibrato. Answers back: a second miaow by itself after the key is let go. | Red line 7, 3 pushes. | Tall wide ears, narrow face, dark mask, paws and tail, blue eyes. |
| MAINE COON | Formants 16 % down. No miaow: a CHIRRUP, rolled at the start and rising 3 semitones at the end. Purr slower, the chest 30 % lower, louder. Trills from 3 on the ears. | Red line 10, never spits; 11 spoonfuls. | Ear tufts, a ruff, long fur, a thick tail. |
| PERSIAN | Quiet, breathy, lax, slow, flat contour. | 6 pushes, a soft landing; red line 9; 5 spoonfuls fill it. | Small low ears, wide flat face, mouth turned down, long fur. |
| RAGDOLL | Soft, a little breathy; a slow loud purr. | Red line 14: it only ever growls. 5 pushes. | Mask with a white blaze, white paws, blue eyes half shut when left alone. |
| BENGAL | Rough, pressed, a strong octave below, the deepest contour. Chatters from 6 and a third faster. | Red line 5; 2 pushes, the hardest landing. | Spots (pale-centred), slim. |
| SPHYNX | Formants 12 % up, raspy, breathy; purr faster and louder. | 12 spoonfuls fill it; emptier bowls make it quieter, rougher and more pressed than any other breed. Red line 9. | No fur or whiskers, very large ears, wrinkles, a thin tail. |

Measured from the simulator (BISCUIT as it comes, C5 held 0.7 s; the purr on C4, its middle 4 s):

| Breed | Miaow: length, calls, level (rms), spectral centre | Purr: pulses a second, half the energy below, level |
| --- | --- | --- |
| MOGGY | 0.97 s, 1, 0.039, 1498 Hz | 22.5, 116 Hz, 0.027 |
| SIAMESE | 2.26 s, 2, 0.049, 1691 Hz | 22.2, 116 Hz, 0.029 |
| MAINE COON | 0.85 s, 1, 0.025, 1341 Hz | 19.8, 82 Hz, 0.034 |
| PERSIAN | 1.05 s, 1, 0.025, 1578 Hz | 22.5, 117 Hz, 0.016 |
| RAGDOLL | 1.02 s, 1, 0.025, 1326 Hz | 20.2, 121 Hz, 0.023 |
| BENGAL | 0.93 s, 1, 0.031, 1559 Hz (the octave below is the strongest pitch found) | 22.2, 116 Hz, 0.029 |
| SPHYNX | 0.97 s, 1, 0.026, 1697 Hz | 24.8, 121 Hz, 0.029 |

Every miaow's pitch in the middle of the hold was 525 Hz (the key is 523). **None of this is from data about those
breeds:** no measurements by breed were found or looked for beyond what is cited above. The numbers are guesses made
from how the breeds are usually described. The Maine Coon's and the Ragdoll's purrs (19.8 and 20.2 a second) are
below the 20.9 to 27.2 that Schötz & Eklund measured in four house cats; whether big cats purr slower was not checked.

**What a measurement cannot say:** whether any of it sounds like a cat, or is pleasant. That needs ears and a real
FM-1. The parts most likely to need tuning by ear are the purr on the small speaker, the hiss's band, and the
balance of the four mouth shapes.

## The chip emulator

With the build of 2026-11-30, `tools/emu.sh cats` (with that build's own line of keys) booted the package on both
flash chips with no fault. Its sound held the four-note chord of miaows, a purr at 22.3 pulses a second, the hiss, and a miaow at 441 Hz for
a MIDI note A4 sent into the TRS jack; its five screens showed what the simulator shows, and the two chips' screens
and sound were identical. The run with the breeds is under "The emulator, with the breeds" below.

Load, from `tools/emu_load.sh` (the emulator counts the first core's instructions inside interrupts; all interrupts
together, by instruction count and not by time, so take it as a guide):

| Run | Share of the first core in interrupts |
| --- | --- |
| Nothing sounding (the room and the shelf still run) | 12.7 % |
| Four cats miaowing | about 27 % |
| Six cats miaowing | about 34 % |
| Four cats purring / four hissing | about 26 % / 25 % |
| Four cats miaowing in the hallway, far off, all five things on the floor | about 30 % |

On a real FM-1, hold REC to read the audio load the platform measures itself.

### The emulator, with the breeds

`tools/emu.sh cats ...` (the line under "Build and check") runs this version's package on both flash chips to the
end of its 12.5 s with no fault. Its screens show the splash (POCKET CATULATOR, IT ONLY MAKES CAT NOISES: the name fits because
`app.h` sets `APP_BIG_FONT FONT_M`; in the larger font it is 256 pixels wide), BISCUIT made a Siamese on ROOM with
knob A, the Siamese miaowing and purring on SCRATCH, and BISCUIT made a Sphynx. The two chips' screens and sound are
identical.

Build report: image 131,264 B (132,972 before the breeds: the breeds added about 6 KB and the smaller splash font
gave back about 8); RAM 30,532 B of 98,304; pool 213,512 B of 344,064 (the screen's canvas 88 KB, the room's delay
lines 125 KB). The breeds' largest table is 560 bytes.

## Unverified

- This version has not run on a synth (the build before the breeds has). Loading cats saved by that build was
  checked in the simulator with a flash image that build wrote there, not with a flash read from the real FM-1.
- Nobody has listened to the six new breeds. See "What a measurement cannot say".
- The load figures above are the earlier build's. The breeds add a few multiplications per voice every 32 samples;
  the load was not measured again.
- The emulator's load is by instruction count. The platform's own `plat_cpu_pct` has not been read on a device.
- USB MIDI in was checked in the simulator only. The chip emulator has no USB host: there a note came in at the TRS
  jack. Pitch bend, the wheel and program changes were checked in the simulator only.
- The screen reader's speech is checked for the messages and the opening line only.

## Name

POCKET CATULATOR since 2026-12-01. The build's files are `catulator*`; the splash, the USB name and the
screen reader say POCKET CATULATOR. The package identity is still `FM-1_35`.

## Build it

```sh
git submodule update --init --recursive
brew install fribidi
base/tools/setup_toolchain.sh --only jieli,ac79-sdk,python     # Docker must be running
./build.sh cats          # the package for the FM-1: apps/cats/build/*.fwsc
./build.sh cats host     # the same firmware as a Mac program, and its checks
```

Install a package with `base/tools/fm1_install.py apps/cats/build/NAME.fwsc` (needs `mido` and `python-rtmidi`).
The guide with pictures is `apps/cats/docs/guide.html`.

## Credit and licence

Made by Monster Robot Soft. Apache-2.0 (`LICENSE`): use it, change it, share it, and keep `NOTICE` with it, which
says who made it first. It is built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and
felucca-bsp by Leo Kuroshita (`base/`, MPL-2.0). This repository is made from FM-3000 (`2eca93f`), where the work is done.
