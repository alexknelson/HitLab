# HitLab

A Mac hitting simulator: one or two 100fps USB cameras watch a ball leave a tee, and the hit plays out on a 3D ballpark sized for the hitter's age.

Setup guide: [docs/SETUP.md](docs/SETUP.md)

Printable calibration targets: [HitLab-targets.pdf](docs/HitLab-targets.pdf)

## Camera

[Arducam 100fps mono global shutter USB camera (OV9281, 720p)](https://link.amazon/B08vEdvhC)

Start with one and run `build/hitlab-cli probe` before buying a second. HitLab has not yet been tested with a real camera.

*As an Amazon Associate I earn from qualifying purchases.*

## Build

Needs the Xcode command line tools and `brew install opencv`. The app links to Homebrew's OpenCV, so it runs only on Macs that have it.

    scripts/make-app.sh          # builds build/HitLab.app and build/hitlab-cli
    build/hitlab-cli selftest    # accuracy on 1,000 rendered hits per setup
    node scripts/check-flight.mjs

## Layout

- `Sources/BallTracker`: C++ detection, 3D fit, flight, calibration, rendered tests
- `Sources/UVC`: manual exposure over USB
- `Sources/Capture`: cameras, clips, printable targets
- `Sources/HitLabApp`: the Mac app and SQLite history
- `web`: the field and all screens; open through any local web server for demo swings

## License

Copyright (C) 2026 alexknelson

HitLab is free software under the [GNU General Public License version 3](LICENSE). It comes with no warranty.

The bundled [three.js](https://threejs.org) files in `web/vendor` keep their own [MIT license](web/vendor/three-LICENSE).
