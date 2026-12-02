# Calculator

Standalone angular-alignment library and desktop runner for live OptiTrack
tracking or CSV replay. Output is JSON Lines with tracking data, source and
calculated error/status when configured.

## Build

Requires CMake 3.24+ and C++20. NatNet is optional for replay and required for
live input. CMake looks for the SDK in `~/optitrack/natnet`; override with
`-DNATNET_ROOT=/path/to/sdk`. Python 3 enables the integration test.

From the repository root:

```sh
cmake -S Calculator -B Calculator/build -DCMAKE_BUILD_TYPE=Release
cmake --build Calculator/build
ctest --test-dir Calculator/build --output-on-failure
```

## Run with mock data

```sh
./Calculator/build/calculator_host --env Calculator/examples/replay.env
```

This calculates known angular errors and exercises missing/untracked tools
using synthetic data. Add `--fast` to skip playback delays.

## Configure live input

Create your local settings file once:

```sh
cp Calculator/.env.example Calculator/.env
```

Set `OPTITRACK_SERVER_IP` to the Motive PC's address and `OPTITRACK_LOCAL_IP`
to this PC's address on the tracking network. Match the connection type and
ports to Motive's streaming settings, then run:

```sh
./Calculator/build/calculator_host --env Calculator/.env
```

`INPUT_MODE=auto` falls back to `REPLAY_FILE` when live input is unavailable.
Use `live` to require a connection, or `replay` to work offline. Every output
identifies its source. Relative replay paths resolve from the `.env` folder.

The template outputs tracking only until angular settings are supplied; see
[REFERENCE.md](REFERENCE.md#tracking-runner) for those settings. `.env` and
`recordings/` are Git-ignored; included examples contain only mock data.

Live Motive connectivity remains unverified. Simulator configuration delivery,
positional guidance and helmet feedback are still planned.

See [REFERENCE.md](REFERENCE.md) for configuration, recording, formats and library
usage, and [ARCHITECTURE.md](ARCHITECTURE.md) for design and planned integration.
