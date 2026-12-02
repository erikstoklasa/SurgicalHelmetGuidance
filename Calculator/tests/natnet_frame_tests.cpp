#include "natnet_frame.hpp"

#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

int main() {
    auto packet = std::make_unique<sFrameOfMocapData>();
    packet->iFrame = 266;
    packet->fTimestamp = 1.25;
    packet->nRigidBodies = 2;
    auto& body = packet->RigidBodies[0];
    body.ID = 17;
    body.x = 0.0416f;
    body.y = 1.1044f;
    body.z = -0.45f;
    body.qx = -0.005f;
    body.qy = 0.125f;
    body.qz = -0.25f;
    body.qw = 0.75f;
    body.MeanError = 0.0002f;
    body.params = 1;
    packet->RigidBodies[1].ID = 42;
    packet->RigidBodies[1].params = 2;
    const auto frame = calculator::copy_natnet_frame(*packet);
    const auto& copied = frame.rigid_bodies.at(0);
    if (frame.frame_number != 266 || frame.timestamp_seconds != 1.25 ||
        frame.rigid_bodies.size() != 2 || copied.tracking_id != 17 ||
        copied.position_m.x != body.x || copied.position_m.y != body.y || copied.position_m.z != body.z ||
        copied.orientation.x != body.qx || copied.orientation.y != body.qy ||
        copied.orientation.z != body.qz || copied.orientation.w != body.qw ||
        copied.mean_error_m != body.MeanError || !copied.tracking_valid ||
        frame.rigid_bodies[1].tracking_valid) {
        std::cerr << "NatNet copying lost source metadata, XYZW order or tracking-valid bit\n";
        return 1;
    }
    body.qw = 0.0f;
    if (copied.orientation.w == 0.0) {
        std::cerr << "Frame retains borrowed SDK memory\n";
        return 1;
    }
    packet->nRigidBodies = 0;
    if (!calculator::copy_natnet_frame(*packet).rigid_bodies.empty()) return 1;
    packet->nRigidBodies = MAX_RIGIDBODIES + 1;
    try {
        calculator::copy_natnet_frame(*packet);
        std::cerr << "Invalid SDK count accepted\n";
        return 1;
    } catch (const std::runtime_error&) {
    }
    return 0;
}
