#include "natnet_frame.hpp"

#include <stdexcept>

namespace calculator {

TrackingFrame copy_natnet_frame(const sFrameOfMocapData& source) {
    if (source.nRigidBodies < 0 || source.nRigidBodies > MAX_RIGIDBODIES) {
        throw std::runtime_error("invalid NatNet rigid-body count");
    }
    TrackingFrame frame{source.iFrame, source.fTimestamp, {}};
    frame.rigid_bodies.reserve(static_cast<std::size_t>(source.nRigidBodies));
    for (int i = 0; i < source.nRigidBodies; ++i) {
        const auto& body = source.RigidBodies[i];
        frame.rigid_bodies.push_back({body.ID, {body.x, body.y, body.z},
            {body.qx, body.qy, body.qz, body.qw}, body.MeanError, (body.params & 0x01) != 0});
    }
    validate_tracking_frame(frame);
    return frame;
}

}
