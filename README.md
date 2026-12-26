# Mori Compositor

Mori Compositor is the Wayland compositor and window-management foundation of the
Mori OS desktop environment. It provides the core display and window-management
functionality that enables the Mori desktop experience: a single process owns the
DRM session, the Wayland server, the window manager and the shell, so the screen
you see when a Mori session starts - wallpaper, menu bar, dock, launcher, window
animations - is drawn by this repository.

Its Wayland server and window-management design are modelled on Chromium's Exo and
Ash, and it carries a Mori-specific addition: an automation interface that asks the
user before another program is allowed to drive the desktop.

## What runs in this process

The layout below is the source tree, not a roadmap.

| Directory | What it implements |
|---|---|
| `src/backend` | DRM/KMS backend, headless backend, logind session takeover |
| `src/wayland` | the Wayland server: socket, clients, security policy, protocol globals |
| `src/wayland/protocols` | the interfaces offered to applications (list below) |
| `src/wm` | window management: activation, placement, desks, alt-tab switcher |
| `src/decoration` | server-side window decorations |
| `src/shell` | the shell drawn by the compositor: menu bar, dock, overview, power actions |
| `src/display` | output configuration, validation, dmabuf scanout policy, colour transforms |
| `src/render` | EGL/GLES rendering, damage tracking, blur, drop shadow, backdrop filter |
| `src/session` | session control, screen saver service, secure container, power button |
| `src/auth` | the login and lock path: PAM backend, greetd backend, authentication UI |
| `src/input` | devices, gestures, pointer constraints, pointer acceleration |
| `src/xwayland` | X11 applications through Xwayland |
| `src/computer_control` | desktop automation interface, with an explicit consent prompt |
| `src/clipboard`, `src/cursor`, `src/scene`, `src/core`, `src/ipc`, `src/tools` | supporting subsystems |

## Wayland interfaces

Offered by `src/wayland/protocols` and described by the XML in `protocols/`:

- **Core:** `wl_compositor`, `wl_shm`, `wl_subcompositor`, `wl_output`, `wl_seat`,
  `xdg_shell`, `xdg_decoration`, `xdg_dialog`, `xdg_foreign`, `xdg_activation`,
  `xdg_toplevel_drag`, `xdg_positioner`
- **Scaling and presentation:** `wp_fractional_scale`, `wp_viewporter`,
  `wp_presentation`, `linux_dmabuf`, `linux_drm_syncobj`
- **Text and input:** `input_method` (v2), `text_input` (v3 and v1),
  `pointer_gestures`, `pointer_constraints`, `relative_pointer`,
  `keyboard_shortcuts_inhibit`, `idle_notify`, `idle_inhibit`, `cursor_shape`,
  `virtual_keyboard`
- **Selection and files:** `data_device`, `data_control` (wlr), `primary_selection`
- **Shell integration:** `cutefish_shell`, `cutefish_status_item`,
  `cutefish_main_menu`, `appmenu`, `gtk_shell`, `foreign_toplevel_list`,
  `surface_blur`, `ext_background_effect`, `image_capture`
- **Mori window policy:** `cutefish_window_hints`, `cutefish_window_placement`
- **Desktop automation:** `cutefish_computer_control`

Interface names keep their upstream spelling because they are a wire contract with
existing clients; see [Naming](#naming-and-provenance).

## Development status

**Status:** buildable and tested source, not a released product. No Mori release,
package or installer image of it exists yet, so the only way to run it is to build it.

The compositor builds and its test suite runs in Mori's continuous integration on
every push and pull request, using the reusable recipe in
[`Morii-OS/.github`](https://github.com/Morii-OS/.github). The repository has no
releases and Mori publishes no download for it yet - no APT repository, no signing
key of its own, no installer image - so the only way to run it today is to build it
from source.

The Mori desktop session as a whole is still being assembled, and no capture of a
running Mori desktop exists yet. Nothing here should be read as a shipped product.

## Screenshot status

No screenshot is shown above, deliberately. `screenshots/desktop.jpg` came with the
repository from the upstream project and shows that project's own desktop; it is
kept as an engineering reference and is not a picture of Mori OS. See
[screenshots/README.md](screenshots/README.md) for what is in that file and what
Mori still needs to capture.

## Dependencies

Build-time: CMake 3.22 or newer, a C++20 compiler, pkg-config, Qt with
`CutefishToolkit` and `CutefishClients` (the `accounts` component), libwayland 1.23
or newer, and the Wayland protocol XMLs in `protocols/`.

Runtime: `xwayland` for X11 applications, `adwaita-icon-theme` for fallback icons.
Tests additionally need `libgtest-dev`.

In Mori's CI the three dependencies are built from Mori sources first:
`mori-icon-theme`, `mori-toolkit` and `mori-framework`.

## Build

```bash
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX:PATH=/usr ..
make
sudo make install
```

Pass `-DBUILD_TESTING=ON` to configure the test suite as well.

## Development and testing

```bash
cmake -DCMAKE_INSTALL_PREFIX:PATH=/usr -DBUILD_TESTING=ON -S . -B build
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

The suite covers the Wayland protocol implementations, window management, input,
display configuration, the shell's models and the computer-control permission flow.
CI runs it against the headless backend, so a test does not need a GPU; hardware
paths are exercised by hand during development.

## Documentation

- [Mori OS overview](https://github.com/Morii-OS/mori-os) - what the project is and
  which repository does what
- [Architecture](https://github.com/Morii-OS/mori-os/blob/main/docs/architecture.md) -
  how the compositor fits with the session, the shell and the toolkit
- [Building Mori](https://github.com/Morii-OS/mori-os/blob/main/docs/building.md) -
  the development environment used by every Mori repository
- [Contributing](https://github.com/Morii-OS/.github/blob/main/CONTRIBUTING.md) and
  [where to ask](https://github.com/Morii-OS/.github/blob/main/SUPPORT.md)

## Naming and provenance

**Upstream.** This repository is Mori's copy of
[`cutefishos/cutefish-compositor`](https://github.com/cutefishos/cutefish-compositor).
No commit was rewritten and no licence header was changed during the migration, so
`git log` and `git blame` still name the original authors. The full record of what
Mori is built on lives in
[`Morii-OS/.github` notice](https://github.com/Morii-OS/.github/blob/main/NOTICE.md).

**Identifiers kept on purpose.** The binary is still `cutefish-compositor`, the C++
namespaces are still `cutefish::`, the CMake targets are still `cutefish-*`, and the
Wayland interfaces are still `cutefish_*_v1`. Renaming any of them would break the
applications and themes built against them, and that migration has not been planned
or scheduled yet; package-name changes are tracked in the packaging repository.

**Reference code.** Parts of the compositor were written with an open-source project
as their reference:

- `src/input/pointer_acceleration.cpp` reimplements the parametric acceleration
  curve of
  [IOHIDFamily](https://github.com/apple-oss-distributions/IOHIDFamily)
  (`IOHIDParametricAcceleration`), with its `HIDAccelCurves` table converted from
  16.16 fixed point. That file is under the Apple Public Source License 2.0; see
  [LICENSE.apsl](LICENSE.apsl).

## License

BSD-3-Clause, copyright the upstream authors; see [LICENSE](LICENSE). Code that
follows Chromium's design keeps its notice in
[LICENSE.chromium](LICENSE.chromium), the Xwayland integration derives from
sommelier and keeps [LICENSE.sommelier](LICENSE.sommelier), and
`src/input/pointer_acceleration.cpp` is distributed under the APSL 2.0
([LICENSE.apsl](LICENSE.apsl)). Mori claims no new copyright over upstream code.
