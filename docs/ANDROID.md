# Android receiver: prerequisites, build, install

Prerequisites (versions actually used, see also `evidence/environment.md`):
- Android SDK with `platforms;android-34`, `build-tools;34.0.0`, NDK `27.1.12297006`, `system-images;android-36;android-tv;x86`
  (`cmdline-tools/latest` installed manually from dl.google.com).
- GStreamer Android SDK 1.24.13 (universal) extracted to `~/Android/gstreamer-sdk` (only the `x86` tree is kept; re-download for other ABIs).
- JDK 17 (installed by `scripts/install.sh android`, or set `M14_JAVA_HOME`), Gradle wrapper 8.9, AGP 8.7.3, Kotlin 2.0.21.
- `rsync`. The GStreamer ndk-build integration cannot handle spaces in paths, so `scripts/build_android.sh`
  mirrors `receiver/` to `~/.m14-build` and builds there.

Build and install: `scripts/build_android.sh install`

The supplied Android TV image uses the x86 ABI. On an x86-64 Fedora or Ubuntu host, check KVM access with
`"${ANDROID_HOME:-$HOME/Android/Sdk}/emulator/emulator" -accel-check`. If `/dev/kvm` is absent, check that CPU
virtualization is enabled in firmware and that the appropriate KVM kernel module is loaded. If `/dev/kvm`
exists but is restricted to the `kvm` group, add your user with `sudo usermod -aG kvm "$USER"`, then log out and back in.

The Fedora launcher uses automatic graphics selection and Qt's X11 backend (XWayland on a Wayland desktop).
The Ubuntu launcher defaults to the renderer used in the original demo, `swiftshader_indirect`, and leaves Qt's
platform selection to the emulator. With an emulator version that has dropped that renderer, use
`M14_EMULATOR_GPU=swiftshader scripts/run_demo.sh --ubuntu`. If automatic graphics selection crashes on Fedora,
try `M14_EMULATOR_GPU=software scripts/run_demo.sh --fedora`. Startup output is in `run/emulator.log`.

The demo launcher enables the AVD's hardware keyboard and uses direct keycode forwarding when the emulator
supports it, so the guest receives keys such as Escape. For an emulator already running with older settings,
close it and restart it with `scripts/run_demo.sh`. Focus the emulator window to use the host keyboard.

Emulator networking: the host servers are reached at `10.0.2.2` (metadata :8080, anchor :8081, RTSP :8556).
RTP/UDP towards the emulator needs a port redirect for the fixed client ports used by the receiver:
`adb emu redir add udp:5000:5000 && adb emu redir add udp:5001:5001`. The demo launcher adds these after emulator startup.

Note on screenshots: TvView renders into a *secure* surface, so `adb screencap` shows black video; the HUD, dialogs
and indicators are captured. Look at the emulator window to see the picture.
