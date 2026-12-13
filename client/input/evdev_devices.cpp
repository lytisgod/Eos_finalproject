#include "client/input/evdev_devices.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <set>
#include <string_view>
#include <sys/ioctl.h>

namespace eos::client {
namespace {

constexpr std::array<unsigned, 4> movementKeys{KEY_W, KEY_A, KEY_S, KEY_D};
constexpr std::size_t bitsPerWord = CHAR_BIT * sizeof(unsigned long);

template <unsigned Maximum>
struct Bits {
    std::array<unsigned long, Maximum / bitsPerWord + 1> words{};

    bool has(unsigned bit) const
    {
        return (words[bit / bitsPerWord] & (1ul << (bit % bitsPerWord))) != 0;
    }
};

FileDescriptor openReadOnly(const std::string& path)
{
    return FileDescriptor(open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC));
}

void readCapabilities(int fd, DeviceCandidate& device)
{
    Bits<KEY_MAX> keys;
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys.words)), keys.words.data()) < 0) {
        device.error = errno;
        return;
    }
    device.keyboard = std::all_of(movementKeys.begin(), movementKeys.end(),
                                  [&](unsigned key) { return keys.has(key); });
    if (keys.has(BTN_LEFT)) {
        Bits<REL_MAX> relative;
        if (ioctl(fd, EVIOCGBIT(EV_REL, sizeof(relative.words)), relative.words.data()) < 0) {
            device.error = errno;
            return;
        }
        device.mouse = relative.has(REL_X) && relative.has(REL_Y);
    }
}

bool isEventNode(const std::filesystem::path& path)
{
    const auto name = path.filename().string();
    return path.parent_path() == "/dev/input" && name.size() > 5 && name.compare(0, 5, "event") == 0 &&
           std::all_of(name.begin() + 5, name.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool isRoleAlias(const std::filesystem::path& path)
{
    const auto name = path.filename().string();
    for (const std::string_view suffix : {"-event-kbd", "-event-mouse"}) {
        if (name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::vector<DeviceCandidate> discoverDevices()
{
    namespace fs = std::filesystem;
    std::vector<DeviceCandidate> devices;
    std::set<fs::path> seen;
    for (const char* directory : {"/dev/input/by-id", "/dev/input/by-path", "/dev/input"}) {
        std::vector<fs::path> paths;
        std::error_code error;
        for (fs::directory_iterator entry(directory, error), end; !error && entry != end; entry.increment(error)) {
            paths.push_back(entry->path());
        }
        std::sort(paths.begin(), paths.end());
        std::stable_partition(paths.begin(), paths.end(), isRoleAlias);
        for (const auto& path : paths) {
            const auto target = fs::canonical(path, error);
            if (error || !isEventNode(target) || !seen.insert(target).second) {
                continue;
            }
            DeviceCandidate device{path.string()};
            const auto fd = openReadOnly(device.path);
            if (fd) {
                readCapabilities(fd.get(), device);
            } else {
                device.error = errno;
            }
            if (device.keyboard || device.mouse || device.error != 0) {
                devices.push_back(std::move(device));
            }
        }
    }
    return devices;
}

FileDescriptor openDevice(const std::string& path, DeviceKind kind, std::string& error)
{
    auto fd = openReadOnly(path);
    if (!fd) {
        error = std::strerror(errno);
        return {};
    }
    DeviceCandidate candidate{path};
    readCapabilities(fd.get(), candidate);
    if (!candidate.supports(kind)) {
        error = candidate.error ? std::strerror(candidate.error) : "incompatible device capabilities";
        return {};
    }
    return fd;
}

bool readHeldButtons(int fd, DeviceKind kind, std::uint8_t& buttons)
{
    Bits<KEY_MAX> keys;
    if (ioctl(fd, EVIOCGKEY(sizeof(keys.words)), keys.words.data()) < 0) {
        return false;
    }
    buttons = 0;
    if (kind == DeviceKind::mouse) {
        if (keys.has(BTN_LEFT)) {
            buttons = InputState::fire;
        }
    } else {
        for (const auto key : movementKeys) {
            if (keys.has(key)) {
                buttons |= buttonFor(kind, key);
            }
        }
    }
    return true;
}

const char* deviceName(DeviceKind kind)
{
    return kind == DeviceKind::keyboard ? "keyboard" : "mouse";
}

}  // namespace eos::client
