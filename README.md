# Mori Compositor

The Mori Wayland compositor: window management, the desktop shell, the lock screen and Xwayland in one process, with its server and window management designed after Chromium's Exo and Ash. It is what you see when the session starts - the menu bar, the Dock, the launcher, the wallpaper, the agent-consent prompt - and it is the component Mori is most defined by.

No screenshot yet. `desktop.jpg` came with the repository from the upstream project, and the desktop in it is Cutefish's own - the wallpaper, the menu bar with the Cutefish logo, the Dock. It is kept as an engineering reference, not as a picture of Mori OS.
Mori's own captures come once the Mori session boots - see [screenshots/README.md](screenshots/README.md).

## Dependencies

cutefish-toolkit, the cutefish-framework clients and libwayland 1.23 or newer.
At runtime it needs `adwaita-icon-theme` and `xwayland`. Tests also need
`libgtest-dev`.

## Build

```bash
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX:PATH=/usr ..
make
sudo make install
```

Pass `-DBUILD_TESTING=ON` to build the tests.

## Open-source references

Parts of the compositor were written with an open-source project as their
reference:

- `src/input/pointer_acceleration.cpp`: pointer acceleration curves,
  reimplemented from [IOHIDFamily](https://github.com/apple-oss-distributions/IOHIDFamily)
  (Apple Public Source License 2.0): `IOHIDParametricAcceleration`'s
  parametric curve. Its curve table is the `HIDAccelCurves` table of
  IOHIDFamily's generic HID pointer, converted from 16.16 fixed point, so
  the file is under the APSL 2.0; see [LICENSE.apsl](LICENSE.apsl).

## License

BSD-3-Clause; see [LICENSE](LICENSE). Files that follow Chromium's code keep
its notice in [LICENSE.chromium](LICENSE.chromium), code from sommelier
in [LICENSE.sommelier](LICENSE.sommelier), and
`src/input/pointer_acceleration.cpp` is under the APSL 2.0
([LICENSE.apsl](LICENSE.apsl)).

## Part of Mori OS

Mori OS is a personal Linux distribution for people at home on a Mac. Its desktop
is derived from the [Cutefish](https://github.com/cutefishos) desktop, and this
repository is Mori's copy of
[`cutefishos/cutefish-compositor`](https://github.com/cutefishos/cutefish-compositor).

**Naming.** The Wayland interfaces it exports keep their upstream names (`cutefish_computer_control_v1`, and the `cutefish_*` shell extensions): an interface name is a wire contract, and the applications built against it are upstream's and Mori's alike.

**Provenance.** No commit was rewritten and no licence header was changed during
the migration, so `git log` and `git blame` in this repository still name the
original authors. The licence terms of each component and the record of what Mori
is built on live in
[`mori-os`](https://github.com/Morii-OS/mori-os) — see
[docs/architecture.md](https://github.com/Morii-OS/mori-os/blob/main/docs/architecture.md)
for how the pieces fit.

**Build.** This repository is compiled and tested by Mori's own continuous
integration, the reusable workflows in
[`Morii-OS/.github`](https://github.com/Morii-OS/.github), against Mori sources on
every push and pull request.

**Status.** Mori CI builds it and runs its 183 tests on every push and pull request. Mori publishes no download yet - no APT repository, no signing key of its own, no ISO to install from - so the way to use it is to build it from source.

**Contributing.** [How to send a change](https://github.com/Morii-OS/.github/blob/main/CONTRIBUTING.md) - [build guide](https://github.com/Morii-OS/mori-os/blob/main/docs/building.md) - [where to ask](https://github.com/Morii-OS/.github/blob/main/SUPPORT.md)
