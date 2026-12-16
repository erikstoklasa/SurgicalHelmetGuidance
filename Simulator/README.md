# Simulation for Surgical Helmet

A C++ application for visualizing and simulating rigid-body tracking data for a surgical helmet guidance system.

The Simulator plays recorded CSV data and generates mock tracking. It includes a 3D scene, tracker roles, trails, playback diagnostics, a presentation demo and MP4 export. Live OptiTrack input belongs to the separate Calculator. The Simulator builds without the NatNet SDK.

## Installation

### Linux / WSL (Ubuntu)

#### 1. Install C++ development tools

```sh
sudo apt update

sudo apt install -y \
  build-essential cmake ninja-build \
  git curl zip unzip tar pkg-config gdb
```

#### 2. Install OpenGL and windowing dependencies

```sh
sudo apt install -y \
  libgl1-mesa-dev libegl1-mesa-dev \
  libx11-dev libxext-dev libxrandr-dev \
  libxcursor-dev libxi-dev libxfixes-dev \
  libxkbcommon-dev libwayland-dev \
  libasound2-dev libpulse-dev \
  libxss-dev python3-jinja2
```

These libraries are needed for OpenGL rendering, SDL3, and other graphical dependencies.

#### 3. Install the 3D model importer

The simulator uses Assimp to import 3D models.

```sh
sudo apt install -y libassimp-dev
```

#### 4. Optional MP4 export

Install FFmpeg with the `libx264` encoder to use **Save MP4**.

### Windows

TBD

### macOS

TBD

## Build the Application

### Linux / WSL

#### 1. Configure the project

Run these commands from the repository root. The first configure downloads the pinned dependencies.

```sh
cmake -S Simulator -B Simulator/build -G Ninja -DCMAKE_BUILD_TYPE=Debug
```

#### 2. Build and test

```sh
cmake --build Simulator/build
ctest --test-dir Simulator/build --output-on-failure
```

#### 3. Run the simulator

```sh
./Simulator/build/surgicalhelmet-simulator
```

The default demo and models use the data and model directories recorded at build time. You can start the executable from any working directory.

| Optional argument | Effect |
|---|---|
| `--csv PATH` | Open another recording. Relative paths start at the current working directory. |
| `--frames N` | Render a positive number of frames and exit without reading or writing ImGui settings. Useful for a quick graphical test. |
| `--help` | List the options and exit without opening a window. |

For a short run with the four-tracker sample, use the following command.

```sh
./Simulator/build/surgicalhelmet-simulator --csv Simulator/data/sample_tracking.csv --frames 12
```

### Windows / macOS

TBD

## Using the Simulator

Drag the floating **Scene Manager** by its title bar or collapse it with the arrow. **F9** hides or restores the controls without changing the view. Choose **CSV replay**, **Mock** or **Interactive** above the tabs.

| Tab | Controls |
|---|---|
| Scene | Playback, tracker names, model roles, axes and trails |
| Scenario | Reference direction, planned depth and interactive exercises |
| LEDs | Layout, steering, feedback style, appearance and test patterns |
| Audio | Mode, volume and preview |
| Diagnostics | Tracking status, selected tracker measurements and display performance |
| Presentation | Camera reset, CSV presentation and MP4 export |

### Interactive exercise

Select **Interactive** to open the table view in **Scenario**. Drag the red handle to tilt the drill around its fixed tip. Right-drag to set the green target. **Random error** introduces a new offset. **Snap aligned** leaves 0.5° of error to demonstrate the 2° lock tolerance.

Drag the blue head around the ring or adjust **Head yaw** and **Head roll**. The LED directions follow the wearer. **Rotate +90 deg** moves the wearer a quarter turn around the table.

| Head control | Range | Default |
|---|---|---|
| Distance from the entry point along the table | 0.60–1.50 m | 0.77 m |
| Height above the table | 0.45–1.50 m | 0.87 m |

Distance and height move the head independently. Neither changes the drill correction. With **Follow head** enabled, **Aim at drill** adjusts the downward viewing angle to center the work area. **Reset exercise** restores the starting pose.

The displayed error is the distance between the two simulated tilt settings in degrees. The instructions describe how to move the handle relative to the head. **Hide target** hides the target and reference while keeping the feedback active. **Simulate tracking loss** holds the pose, turns off the LEDs and triggers a warning if audio is on. Returning to CSV restores the replay camera and resumes from the same time if it was playing.

### Feedback

The interactive exercise and the bundled demo provide synthetic cues. The demo follows a fixed script, even if you edit tracker roles or the reference. Turn it off with **Scenario → Scripted feedback**. Other recordings and mock tracking have no calculated guidance. You can still try LED test patterns and the audio preview.

- **LEDs** offers four directions, top or bottom with side strips, and solid zones. Choose standard colors, monochrome, dark on target, brightness or moving marquee. Solid zones stay static. **Identify strips** marks the first LED in each strip white. **Reverse** changes the test pattern order. Choose **Resume guidance** to leave a pattern. Dragging on the table, selecting a preset or changing steering, layout or feedback style also restores guidance.
- **Pull** means move toward the light. **Push** means move away. This choice also changes stereo cues. The text always shows the actual movement to make.
- **Audio** starts off. Mode A varies pulse timing with total error. Mode B maps horizontal error to pitch and vertical error to timing. Mode C alternates left/right stereo cues with high/low tones for up/down. **Preview sweep** plays a sample approach without changing the scene.

The alignment threshold is 2°. The audio confirmation plays once and resets above 2.5°. The Simulator uses local audio and on-screen LEDs. It has no connection to the Calculator or helmet.

| Shortcut | Action |
|---|---|
| **0**, **A**, **B**, **C** | Silence audio or select pulse, pulse and pitch, or stereo |
| **T** | Toggle tracking loss in Interactive, also available in Scenario and Audio |
| **H** | Toggle the helmet camera |
| **F9** | Hide or restore controls, or leave a presentation |

### Tracking Sources

#### Mock Tracking

Generates simulated positions and rotations.

Useful for testing the application without recorded data or OptiTrack hardware.

#### CSV Playback

Loads prerecorded tracking frames from a CSV file.

The default recording is `Simulator/data/presentation_demo.csv`. Regenerate it with `python3 Simulator/tools/generate_presentation_demo.py` from the repository root. Use the playback controls to pause, change speed, seek or restart.

The project CSV uses the following columns.

```csv
frame,time,id,x,y,z,qx,qy,qz,qw,mean_error,valid
```

Positions are expressed in meters.

Timestamps are in seconds. Use one row per tracker per frame, with a shared timestamp. A frame with no bodies has only the frame number and time followed by ten commas.

If a tracker disappears or reports `valid=0`, the Scene tab marks it **Tracking lost** and the model holds its last valid position and orientation. Seeking into a gap uses the last valid pose before that point in the recording. **Waiting** means the tracker has no earlier valid pose. The model appears when its first valid pose arrives. Held poses do not add trail samples or count as current measurements.

### Camera Controls

Toggle **Follow head** with **H** or the checkbox above the tabs. The camera follows the position and rotation of the tracker assigned to **Head**. It hides the head mesh and retains the last valid pose during tracking loss. Switch it off to return to the previous orbit view.

The camera looks along local +Z from the head origin. Positive **Camera tilt** looks downward. In Interactive, the head tilts first and rolls around the resulting line of sight. The demo and interactive exercise start at 40° so the table is visible. Other recordings and mock input start at 0°. These are simulated viewing angles.

Orbit controls work outside the floating panel.

| Input | Action |
|---|---|
| Left mouse drag | Rotate / orbit camera |
| Middle mouse drag | Move / pan camera |
| Mouse wheel | Zoom in or out |
| Reset Camera | Restore default camera position |

### Visualization

Rigid bodies are displayed in a 3D coordinate system.

Available visualization features include:

- 3D ground and grid
- World coordinate axes
- Selected-body highlighting
- Local XYZ axes
- Movement trails
- Imported 3D models for scenario objects

Local body axes can be configured to show:

- Always
- Selected only
- Hidden

Movement trails can be enabled or disabled, and their history length can be adjusted.

### Tracking Diagnostics

The Body Inspector displays tracking information for the selected rigid body.

This includes:

- Tracking ID
- Tracking validity
- Mean tracking error
- Position
- Quaternion rotation
- Euler angles
- Movement speed
- Recent speed history

The application also displays its rendering FPS and an estimated tracking frame rate.

## Scenarios

Scenarios describe what the tracked objects represent and how they are used in a simulation.

### Tracker Roles

Trackers can currently be assigned the following roles:

| Role | Description |
|---|---|
| Unassigned | Generic tracked rigid body |
| Head | Represents the tracked head |
| Drill | Represents the tracked drilling instrument |
| Target | Represents the tracked target |

Each role can be assigned to one tracker at a time.

Tracker names and roles are independent of OptiTrack tracking IDs.

### Sample Scenario

The bundled demo assigns tracking IDs 1, 2 and 3 to Head, Drill and Target at startup. **Load Sample Scenario** restores those roles and restarts playback with a visible reference, yaw 180°, elevation 0° and a planned depth of 50 mm. Assign roles manually for other recordings.

### Manual Reference

The Target supplies the entry point and orientation. Yaw (−180° to +180°) and elevation (−89° to +89°) set the direction relative to the Target. The external yellow arrow points toward the entry. **Depth (mm)** extends the line from that point into the target along the planned direction. The slider changes the planned endpoint and leaves the external arrow in place.

### Presentation and export

**Start Presentation** restarts the CSV and hides controls, axes and trails. Presentations and MP4 exports use the helmet view when **Follow head** is enabled. Otherwise the camera orbits the scene. **F9** returns to the previous camera and controls. Outside presentation mode, F9 toggles the controls.

**Save MP4** renders the loaded recording at 30 fps with the current LED settings and no audio. It writes `recordings/presentation_demo.mp4` under the working directory and overwrites any existing export at that path.

## 3D Models

The simulator uses external 3D model files rather than hardcoded geometry for scenario objects.

The current models are simple representations:

- **Head:** Oval head model
- **Drill:** Pen-shaped drilling tool
- **Target:** Bullseye-shaped target

Models are stored in:

```text
assets/models/
```

Currently used files:

```text
head.glb
drill_pen.glb
target.glb
```

Models are loaded using Assimp and rendered with OpenGL.

The position and rotation of each model follow the corresponding tracked rigid body.

**Important:** Visual models do not yet include calibrated offsets between the OptiTrack tracker, the physical object, and important points such as the drill tip.

## Further Information

### Technologies

The project uses:

| Technology | Purpose |
|---|---|
| C++20 | Main programming language |
| CMake | Build system |
| SDL3 | Windows and input handling |
| OpenGL 3.3 | 3D rendering |
| GLAD | OpenGL function loading |
| GLM | Vector, matrix and quaternion mathematics |
| Dear ImGui | User interface |
| Assimp | 3D model importing |
| FFmpeg | Optional MP4 export |

### Folder Structure

```text
project/
├── assets/
│   └── models/
├── core/
├── data/
├── scenarios/
├── sources/
├── src/
├── tests/
├── tools/
├── CMakeLists.txt
└── README.md
```

#### `src/`

Contains the main application code, user interface, viewport rendering and OpenGL setup.

Important files include:

- `main.cpp` — Application initialization and main loop
- `viewport.hpp` / `viewport.cpp` — 3D scene rendering and camera

#### `core/`

Contains shared data structures and application logic.

Examples:

- Rigid bodies
- Scene management
- Tracking frames
- Movement trails
- Tracking diagnostics
- Scenario reference

#### `sources/`

Contains the different tracking data sources.

Currently includes:

- `mock_tracking.hpp`
- `csv_tracking.hpp`
- `csv_playback.hpp`

Each source provides tracking information that can be converted into the application's common `TrackingFrame` structure.

#### `scenarios/`

Intended for saved simulation configurations.

Future scenario files may store tracker role assignments, reference angles, object offsets, tolerances and other simulation settings.

Scenario file persistence is not yet implemented.

#### `assets/`

Contains external resources used by the simulator.

Currently mainly 3D models in GLB format.

#### `data/`

Contains recorded and generated tracking data.

The default CSV recording is stored here.

#### `tools/`

Contains helper scripts and development utilities, such as the sample tracking data generator.

## Planned Features

- Add an in-app CSV file picker as tracked in [TODO.md](../TODO.md)
- Save and load scenario configurations
- Exchange scenario settings and calculated feedback with the Calculator
- Improve model positioning, scaling and calibration
