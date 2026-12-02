#pragma once

#include "calculator/tracking_frame.hpp"

#include <NatNetTypes.h>

namespace calculator {

TrackingFrame copy_natnet_frame(const sFrameOfMocapData& source);

}
