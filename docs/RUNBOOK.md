# Run the demonstration on Fedora or Ubuntu

Ubuntu 24.04 is the specification’s reference host. Fedora 45 Workstation has its own package list, Python interpreter, and emulator graphics settings. Run the commands from the checkout as your regular user. The host step prompts for package installation when needed.

## Ubuntu 24.04

```bash
scripts/install.sh --ubuntu host
scripts/install.sh --ubuntu android
scripts/run_demo.sh --ubuntu
```

## Fedora 45 Workstation

On Fedora, enable [RPM Fusion Free](https://docs.fedoraproject.org/en-US/quick-docs/rpmfusion-setup/) if it is absent. The media tools require FFmpeg with the `libx264` encoder. If `ffmpeg-free` is installed, review and accept the package replacement with:

```bash
sudo dnf swap ffmpeg-free ffmpeg --allowerasing
```

The Fedora installer uses Python 3.13 for the metadata virtual environment. Ubuntu uses its system Python 3. Set `M14_PYTHON` to select another compatible interpreter if needed.

```bash
scripts/install.sh --fedora host
scripts/install.sh --fedora android
scripts/run_demo.sh --fedora
```

## Options for both distributions

Use `all` to combine the host and Android install steps, or `--skip-system-packages` if you have installed the host dependencies yourself. The scripts detect the host distribution when you omit the flag. Add `--no-emulator` to the demo command to start only the servers. Put `M14_MEDIA=media-user` before the demo command to use imported videos. See [Android setup](ANDROID.md) for emulator prerequisites and graphics options.

## Manual procedure

1. `python3 media-tools/prepare_media.py --scale 0.25 --out media` (about 6 s; use the default scale for long programmes)
2. `cmake -S servers/streaming -B build/streaming && cmake --build build/streaming`
3. `python3 -m venv servers/metadata/.venv && servers/metadata/.venv/bin/pip install -r servers/metadata/requirements.txt`
4. `scripts/run_head_end.sh media` (starts the streaming head-end on :8556/:8081 and the REST server on :8080 with one shared epoch)
5. Emulator: `emulator -avd Television_1080p -no-snapshot`, then forward UDP for RTP:
   `printf 'redir add udp:5000:5000\nredir add udp:5001:5001\nquit\n' | nc localhost 5554` (needs the console auth token from `~/.emulator_console_auth_token`)
6. Build/install the APK: see `docs/ANDROID.md`.
7. Host tests: `ctest --test-dir build/native` (see README).
