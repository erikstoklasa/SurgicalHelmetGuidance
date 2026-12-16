#include "calculator/natnet_source.hpp"

#include <stdexcept>

#ifdef CALCULATOR_HAS_NATNET
#include "natnet_frame.hpp"

#include <NatNetCAPI.h>
#include <NatNetClient.h>

#include <condition_variable>
#include <cstdio>
#include <exception>
#include <mutex>
#include <utility>
#endif

namespace calculator {

#ifdef CALCULATOR_HAS_NATNET
namespace {

void NATNET_CALLCONV log_message(Verbosity level, const char* message) {
    if (level >= Verbosity_Warning && message) {
        std::fprintf(stderr, "NatNet: %s\n", message);
    }
}

}

struct NatNetSource::Impl {
    NetworkSettings settings;
    std::mutex mutex;
    std::condition_variable ready;
    std::optional<TrackingFrame> latest;
    std::chrono::steady_clock::time_point received_at;
    std::optional<std::int32_t> last_frame;
    double last_timestamp = 0.0;
    std::exception_ptr error;
    NatNetClient client;

    ~Impl() { client.Disconnect(); }

    static void NATNET_CALLCONV on_frame(sFrameOfMocapData* data, void* context) noexcept {
        if (!data || !context) return;
        auto& self = *static_cast<Impl*>(context);
        try {
            const auto received = std::chrono::steady_clock::now();
            auto frame = copy_natnet_frame(*data);
            std::lock_guard lock(self.mutex);
            if (self.last_frame && (frame.frame_number <= *self.last_frame ||
                                   frame.timestamp_seconds < self.last_timestamp)) {
                return;
            }
            self.last_frame = frame.frame_number;
            self.last_timestamp = frame.timestamp_seconds;
            self.latest = std::move(frame);
            self.received_at = received;
            self.ready.notify_one();
        } catch (...) {
            std::lock_guard lock(self.mutex);
            self.error = std::current_exception();
            self.ready.notify_one();
        }
    }
};
#else
struct NatNetSource::Impl {};
#endif

NatNetSource::NatNetSource() = default;
NatNetSource::~NatNetSource() = default;

void NatNetSource::disconnect() { impl_.reset(); }

void NatNetSource::connect(const NetworkSettings& settings) {
    disconnect();
    if (settings.server_ip.empty() || settings.local_ip.empty()) {
        throw std::runtime_error("set OPTITRACK_SERVER_IP and OPTITRACK_LOCAL_IP for live input");
    }
#ifdef CALCULATOR_HAS_NATNET
    NatNet_SetLogCallback(log_message);
    impl_ = std::make_unique<Impl>();
    impl_->settings = settings;
    auto& client = impl_->client;
    if (client.SetFrameReceivedCallback(Impl::on_frame, impl_.get()) != ErrorCode_OK) {
        throw std::runtime_error("NatNet frame callback registration failed");
    }
    sNatNetClientConnectParams parameters;
    parameters.connectionType = settings.multicast ? ConnectionType_Multicast : ConnectionType_Unicast;
    parameters.serverAddress = impl_->settings.server_ip.c_str();
    parameters.localAddress = impl_->settings.local_ip.c_str();
    parameters.serverCommandPort = settings.command_port;
    parameters.serverDataPort = settings.data_port;
    parameters.multicastAddress = impl_->settings.multicast_ip.c_str();
    const auto connected = client.Connect(parameters);
    if (connected != ErrorCode_OK) {
        throw std::runtime_error("NatNet connection failed (SDK error " + std::to_string(connected) + ")");
    }
    sServerDescription server{};
    if (client.GetServerDescription(&server) != ErrorCode_OK || !server.HostPresent) {
        throw std::runtime_error("Motive did not provide a server description");
    }
    sDataDescriptions* descriptions = nullptr;
    const auto described = client.GetDataDescriptionList(&descriptions);
    if (descriptions) NatNet_FreeDescriptions(descriptions);
    if (described != ErrorCode_OK) {
        throw std::runtime_error("Motive did not provide data descriptions");
    }
#else
    throw std::runtime_error("NatNet support is not built; set NATNET_ROOT and rebuild, or use replay");
#endif
}

std::optional<TrackingFrame> NatNetSource::wait_next(std::chrono::milliseconds timeout) {
#ifdef CALCULATOR_HAS_NATNET
    if (!impl_) throw std::runtime_error("NatNet is not connected");
    std::unique_lock lock(impl_->mutex);
    if (!impl_->ready.wait_for(lock, timeout, [&] { return impl_->latest || impl_->error; })) {
        return std::nullopt;
    }
    if (impl_->error) std::rethrow_exception(impl_->error);
    if (std::chrono::steady_clock::now() - impl_->received_at > timeout) {
        impl_->latest.reset();
        return std::nullopt;
    }
    auto frame = std::move(impl_->latest);
    impl_->latest.reset();
    return frame;
#else
    static_cast<void>(timeout);
    throw std::runtime_error("NatNet support is not built");
#endif
}

}
