import json
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile


host = Path(sys.argv[1]).resolve()
project = Path(sys.argv[2]).resolve()
env_keys = (
    "INPUT_MODE", "OPTITRACK_SERVER_IP", "OPTITRACK_LOCAL_IP", "OPTITRACK_CONNECTION_TYPE",
    "OPTITRACK_COMMAND_PORT", "OPTITRACK_DATA_PORT", "OPTITRACK_MULTICAST_IP", "INPUT_TIMEOUT_MS",
    "REPLAY_FILE", "REPLAY_SPEED", "TOOL_TRACKING_ID", "TARGET_TRACKING_ID", "TOOL_AXIS_LOCAL",
    "REFERENCE_DIRECTION_TARGET_LOCAL", "ANGULAR_TOLERANCE_DEG", "CONFIGURATION_REVISION",
)
environment = {key: value for key, value in os.environ.items() if key not in env_keys}


def run(*arguments, success=True, extra_env=None, cwd=None):
    completed = subprocess.run(
        [str(host), *map(str, arguments)], text=True, capture_output=True,
        env={**environment, **(extra_env or {})}, cwd=cwd, timeout=15,
    )
    assert (completed.returncode == 0) == success, completed.stderr
    frames = [json.loads(line) for line in completed.stdout.splitlines()]
    return frames, completed.stderr


frames, _ = run("--env", project / "examples/replay.env", "--fast")
assert len(frames) == 7
assert all(frame["source"] == "replay" for frame in frames)
for index, expected in enumerate((0, math.pi / 2, math.pi)):
    measurement = frames[index]["angular_result"]["measurement"]
    assert math.isclose(measurement["error_radians"], expected, abs_tol=1e-12)
    assert measurement["aligned"] == (index == 0)
assert frames[3]["angular_result"]["status"] == "ToolNotTracked"
assert frames[4]["angular_result"]["status"] == "MissingTool"
assert frames[5]["rigid_bodies"] == []
assert all(frame["angular_result"]["measurement"] is None for frame in frames[3:6])
assert frames[6]["angular_result"]["measurement"]["aligned"]

with tempfile.TemporaryDirectory() as temporary:
    directory = Path(temporary)
    frames, messages = run(
        "--env", project / ".env.example", "--fast", "--max-frames", 2, cwd=directory,
    )
    assert len(frames) == 2 and all(frame["angular_result"] is None for frame in frames)
    assert "Switching to replay" in messages
    frames, messages = run(
        "--env", project / ".env.example", "--source", "live", success=False,
    )
    assert not frames and "OPTITRACK_SERVER_IP" in messages
    record = directory / "recording.csv"
    frames, messages = run(
        "--env", project / ".env.example", "--record", record, "--fast", "--max-frames", 1,
    )
    assert len(frames) == 1 and not record.exists()
    assert "Replay frames will not be written" in messages
    record.write_text("existing recording\n")
    run("--env", project / ".env.example", "--record", record, success=False)
    assert record.read_text() == "existing recording\n"
    frames, _ = run(
        "--env", project / "examples/replay.env", "--fast", "--max-frames", 1,
        extra_env={"ANGULAR_TOLERANCE_DEG": "180", "CONFIGURATION_REVISION": "9"},
    )
    assert frames[0]["angular_result"]["configuration_revision"] == 9
    run("--env", project / "examples/replay.env", "--fast", "--max-frames", "0", success=False)
    run("--env", project / "examples/replay.env", "--record", directory / "new.csv", success=False)
    malformed = directory / "bad.csv"
    malformed.write_text("bad header\n")
    frames, _ = run(
        "--env", project / "examples/replay.env", "--fast",
        extra_env={"REPLAY_FILE": str(malformed)}, success=False,
    )
    assert not frames
    empty = directory / "empty.csv"
    empty.write_text("frame,time,id,x,y,z,qx,qy,qz,qw,mean_error,valid\n")
    frames, _ = run(
        "--env", project / "examples/replay.env", "--fast",
        extra_env={"REPLAY_FILE": str(empty)}, success=False,
    )
    assert not frames

frames, _ = run(
    "--env", project / ".env.example", "--source", "replay", "--fast",
    extra_env={"REPLAY_FILE": str(project.parent / "Simulator/data/sample_tracking.csv")},
)
assert len(frames) == 720 and all(len(frame["rigid_bodies"]) == 4 for frame in frames)
print("Replay, fallback, configuration overrides, provenance and failure checks passed.")
