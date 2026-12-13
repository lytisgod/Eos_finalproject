#pragma once

#include "client/input/evdev_state.hpp"
#include "common/utility/file_descriptor.hpp"

#include <string>
#include <vector>

namespace eos::client {

struct DeviceCandidate {
    std::string path;
    bool keyboard = false;
    bool mouse = false;
    int error = 0;

    bool supports(DeviceKind kind) const { return kind == DeviceKind::keyboard ? keyboard : mouse; }
};

std::vector<DeviceCandidate> discoverDevices();
FileDescriptor openDevice(const std::string& path, DeviceKind kind, std::string& error);
bool readHeldButtons(int fd, DeviceKind kind, std::uint8_t& buttons);
const char* deviceName(DeviceKind kind);

}  // namespace eos::client
