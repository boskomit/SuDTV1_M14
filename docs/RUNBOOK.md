# Run the demonstration (host Ubuntu 24.04 + Android TV emulator)

1. `python3 media-tools/prepare_media.py --scale 0.25 --out media` (about 6 s; use the default scale for long programmes)
2. `cmake -S servers/streaming -B build/streaming && cmake --build build/streaming`
3. `python3 -m venv servers/metadata/.venv && servers/metadata/.venv/bin/pip install -r servers/metadata/requirements.txt`
4. `scripts/run_head_end.sh media` (starts the streaming head-end on :8556/:8081 and the REST server on :8080 with one shared epoch)
5. Emulator: `emulator -avd Television_1080p -no-snapshot`, then forward UDP for RTP:
   `printf 'redir add udp:5000:5000\nredir add udp:5001:5001\nquit\n' | nc localhost 5554` (needs the console auth token from `~/.emulator_console_auth_token`)
6. Build/install the APK: see `docs/ANDROID.md`.
7. Host tests: `ctest --test-dir build/native` (see README).
