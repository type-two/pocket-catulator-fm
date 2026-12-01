# POCKET CATULATOR

The POCKET CATULATOR is a firmware for the M-VAVE FM-1 that only makes cat noises: miaows, purrs, chirps, yowls, growls and
hisses, all synthesised. You feed the cat, scratch it, let it knock things off a shelf and choose which room it is
in. No control is a synth word.

![The POCKET CATULATOR's SCRATCH screen: a ginger cat on its side on a rug, purring with its eyes shut, a hand under its chin](manual/img/scratch-chin-purr.png "The POCKET CATULATOR on the FM-1's screen")

This is version {{VERSION}}. You install it at your own risk, and the installer can put M-VAVE's own firmware back.

**Which firmware does my FM-1 need first?** We recommend M-VAVE's own version 016, the current one: that is what this was installed over and tested on. If yours is older, update it first with M-VAVE's M-UPGRADE. Older versions may well work, but we haven't tried them. After that, updates and the other Monster Robot Soft firmwares install straight over each other.

- [Try it in the browser](emu/). Play it right here, with sound. It runs the same code as the FM-1, so you don't
  need one to hear it.
- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB.
- The [Manual](manual/) explains the four screens and what each control really does.
- [Download {{PKG}}](firmware/{{PKG}}) to use the command-line installer: `python3 tools/fm1_install.py {{PKG}}`.
- Made by Monster Robot Soft. The [source](https://github.com/type-two/pocket-catulator-fm) is under Apache-2.0: use it and change it as you like, and keep the credit. It is built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and felucca-bsp by Leo Kuroshita (MPL-2.0).

M-VAVE and FM-1 are trademarks of their owners. The POCKET CATULATOR is not affiliated with M-VAVE.
