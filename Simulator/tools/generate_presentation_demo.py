
import csv
import math
from pathlib import Path

FPS = 120
DURATION = 15.0

# CSV tracking IDs: DO NOT change them again.
HEAD_ID = 1
DRILL_ID = 2
TARGET_ID = 3

# World positions in meters.
HEAD_POS = (-0.65, 1.12, -0.35)
HEAD_YAW_DEG = 65.0
TARGET_POS = (0.48, 0.006, 0.22)

# The drill GLB has its visual tip at local Z = +0.353 m.
# Match this to the scale used in viewport.cpp.
DRILL_MODEL_SCALE = 0.80
DRILL_TIP_OFFSET = 0.353 * DRILL_MODEL_SCALE

# Keep the drill tip fixed just above the target.
# The drill's body will move around this point as it rotates.
PIVOT_TIP = (
    TARGET_POS[0],
    TARGET_POS[1] + 0.002,
    TARGET_POS[2]
)


def demo_direction(x_deg, z_deg):
    """Drill local +Z pointing downward with angular offsets."""
    return (
        math.tan(math.radians(x_deg)),
        -1.0,
        math.tan(math.radians(z_deg))
    )


# (time, drill tip position, pointing direction)
# The tip stays fixed; the handle changes orientation.
DRILL_KEYFRAMES = [
    (0.0,  PIVOT_TIP, demo_direction(-16, 12)),
    (1.5,  PIVOT_TIP, demo_direction(-16, 12)),

    # First correction: coarse to fine
    (3.5,  PIVOT_TIP, demo_direction(-7, 6)),
    (5.5,  PIVOT_TIP, demo_direction(-2, 1)),
    (6.5,  PIVOT_TIP, demo_direction(0, 0)),
    (7.5,  PIVOT_TIP, demo_direction(0, 0)),

    # Small overshoot in the opposite direction
    (8.7,  PIVOT_TIP, demo_direction(9, -6)),
    (10.4, PIVOT_TIP, demo_direction(4, -3)),

    # Final correction and hold
    (11.5, PIVOT_TIP, demo_direction(0, 0)),
    (15.0, PIVOT_TIP, demo_direction(0, 0)),
]



def normalize(v):
    length = math.sqrt(sum(x * x for x in v))
    return tuple(x / length for x in v)


def lerp3(a, b, u):
    return tuple(
        x + (y - x) * u
        for x, y in zip(a, b)
    )


def smooth(u):
    u = max(0.0, min(1.0, u))
    return u * u * (3.0 - 2.0 * u)


def drill_pose(t):
    pairs = zip(
        DRILL_KEYFRAMES,
        DRILL_KEYFRAMES[1:]
    )

    for (t0, p0, d0), (t1, p1, d1) in pairs:
        if t <= t1:
            u = smooth((t - t0) / (t1 - t0))

            position = lerp3(p0, p1, u)
            direction = normalize(lerp3(d0, d1, u))

            return position, direction

    _, p, d = DRILL_KEYFRAMES[-1]
    return p, normalize(d)


def rotation_from_local_z(direction):
    """
    Quaternion in CSV xyzw order.
    Rotates drill model's local +Z toward 'direction'.
    """
    x, y, z = normalize(direction)

    return normalize((
        -y,
        x,
        0.0,
        1.0 + z
    ))


def write_body(
    writer, frame, t, tracking_id, position, quaternion
):
    writer.writerow([
        frame,
        f"{t:.6f}",
        tracking_id,
        *(f"{v:.6f}" for v in position),
        *(f"{v:.8f}" for v in quaternion),
        "0.0002",
        1
    ])


def main():
    project_root = Path(__file__).resolve().parents[1]

    output = (
        project_root / "data" / "presentation_demo.csv"
    )

    output.parent.mkdir(parents=True, exist_ok=True)

    identity = (0.0, 0.0, 0.0, 1.0)
    head_angle = math.radians(HEAD_YAW_DEG / 2.0)

    head_rotation = (
        0.0,
        math.sin(head_angle),
        0.0,
        math.cos(head_angle)
    )

    # Target disc lies horizontally on the ground,
    # with its front side facing upward.
    target_rotation = (
        -math.sqrt(0.5),
        0.0,
        0.0,
        math.sqrt(0.5)
    )

    with output.open("w", newline="") as file:
        writer = csv.writer(file)

        writer.writerow([
            "frame", "time", "id",
            "x", "y", "z",
            "qx", "qy", "qz", "qw",
            "mean_error", "valid"
        ])

        for frame in range(round(DURATION * FPS) + 1):
            t = frame / FPS

            tip, direction = drill_pose(t)

            # Place model origin so its actual tip
            # follows our desired animated tip position.
            drill_origin = tuple(
                tip[i] - DRILL_TIP_OFFSET * direction[i]
                for i in range(3)
            )

            drill_rotation = rotation_from_local_z(
                direction
            )

            # 1 = Head: fixed, above ground
            write_body(
                writer, frame, t,
                HEAD_ID, HEAD_POS, head_rotation
            )

            # 2 = Drill: animated position AND rotation
            write_body(
                writer, frame, t,
                DRILL_ID, drill_origin, drill_rotation
            )

            # 3 = Target: fixed, flat on the ground
            write_body(
                writer, frame, t,
                TARGET_ID, TARGET_POS, target_rotation
            )

    initial_direction = normalize(
        DRILL_KEYFRAMES[0][2]
    )

    tilt = math.degrees(
        math.acos(-initial_direction[1])
    )

    print(f"Generated {output}")
    print("Tracker 1 = Head (stationary)")
    print("Tracker 2 = Drill (animated)")
    print("Tracker 3 = Target (stationary)")
    print(f"Drill rotation: {tilt:.1f}° tilted -> 0°")


if __name__ == "__main__":
    main()
