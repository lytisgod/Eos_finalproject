#include "client/input/evdev_input.hpp"
#include "common/protocol/session_transport.hpp"
#include "common/utility/udp_diagnostic.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <iostream>
#include <optional>

namespace {
using namespace eos;
using namespace eos::protocol;
using namespace std::chrono_literals;

constexpr auto inputPeriod = std::chrono::nanoseconds(1'000'000'000 / 60);

struct Options {
    sockaddr_in local{};
    sockaddr_in host{};
    std::string keyboard;
    std::string mouse;
    std::chrono::seconds duration{0};
    bool scripted = false;
};

void usage()
{
    std::cout << "Usage: phase5_client SOURCE_IP HOST_IP PORT "
                 "[--keyboard PATH] [--mouse PATH] [--seconds N] [--scripted]\n";
}

bool parse(int argc, char* argv[], Options& options)
{
    std::uint64_t port = 0;
    if (argc < 4 || !diagnostic::parseUnsigned(argv[3], port) || port == 0 || port > 65535 ||
        !diagnostic::makeAddress(argv[1], 0, options.local) ||
        !diagnostic::makeAddress(argv[2], static_cast<std::uint16_t>(port), options.host)) {
        return false;
    }
    for (int i = 4; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--scripted") {
            options.scripted = true;
            continue;
        }
        if (++i == argc || argv[i][0] == '\0') {
            return false;
        }
        if (option == "--keyboard") {
            options.keyboard = argv[i];
        } else if (option == "--mouse") {
            options.mouse = argv[i];
        } else if (option == "--seconds") {
            std::uint64_t seconds = 0;
            if (!diagnostic::parseUnsigned(argv[i], seconds) || seconds > 86400) {
                return false;
            }
            options.duration = std::chrono::seconds(seconds);
        } else {
            return false;
        }
    }
    return !options.scripted || (options.keyboard.empty() && options.mouse.empty());
}

class ClientLink {
public:
    explicit ClientLink(const Options& options) : socket_(options.local), host_(options.host)
    {
        restart(start_);
    }

    int fd() const { return socket_.fd(); }
    Clock::time_point wakeAt() const
    {
        const auto sendAt = connected_ ? std::min(nextProbe_, nextInput_) : nextProbe_;
        return std::min(deadline_, sendAt);
    }

    void service(Clock::time_point now, InputState input, unsigned choice)
    {
        if (now >= deadline_) {
            if (connected_) {
                std::cout << "client_session=expired id=" << id_ << std::endl;
            }
            restart(now);
        }
        receive(now);
        if (choice != 0 && connected_ && round_ != 0 && question_ != 0) {
            const auto bytes = encodeAnswer({id_, ++answerSequence_, timestampUs(start_, now), round_, question_,
                                             static_cast<std::uint8_t>(choice)});
            if (socket_.send(bytes.data(), bytes.size(), host_)) {
                std::cout << "quiz_choice_sent question=" << question_ << " choice=" << choice << std::endl;
            } else {
                ++sendErrors_;
            }
        }
        if (now >= nextProbe_) {
            if (id_ == 0) {
                SessionPacket hello{SessionType::hello};
                hello.nonce = nonce_;
                send(hello, now);
            } else {
                send({SessionType::heartbeat, id_, ++probeSequence_}, now);
            }
            nextProbe_ = now + probeInterval;
        }
        if (connected_ && now >= nextInput_) {
            const auto bytes = encodeInput({id_, ++inputSequence_, timestampUs(start_, now), input});
            if (socket_.send(bytes.data(), bytes.size(), host_)) {
                ++sent_;
            } else {
                ++sendErrors_;
            }
            nextInput_ += inputPeriod * ((now - nextInput_) / inputPeriod + 1);
        }
    }

    bool printSummary() const
    {
        std::cout << "client_summary connections=" << connections_ << " snapshots_sent=" << sent_
                  << " send_errors=" << sendErrors_ << " receive_errors=" << socket_.receiveErrors() << '\n';
        return connections_ > 0;
    }

private:
    void restart(Clock::time_point now)
    {
        nonce_ = randomToken();
        id_ = 0;
        probeSequence_ = 0;
        inputSequence_ = 0;
        newestReply_ = 0;
        answerSequence_ = 0;
        round_ = 0;
        question_ = 0;
        connected_ = false;
        deadline_ = now + sessionTimeout;
        nextProbe_ = now;
    }

    void send(SessionPacket packet, Clock::time_point now)
    {
        packet.timestampUs = timestampUs(start_, now);
        const auto bytes = encodeSession(packet);
        if (!socket_.send(bytes.bytes.data(), bytes.size, host_)) {
            ++sendErrors_;
        }
    }

    void receive(Clock::time_point now)
    {
        ReceivedDatagram datagram;
        for (int i = 0; i < packetsPerPoll && socket_.receive(datagram); ++i) {
            if (datagram.source.sin_family != AF_INET || datagram.source.sin_port != host_.sin_port ||
                datagram.source.sin_addr.s_addr != host_.sin_addr.s_addr ||
                datagram.size > datagram.bytes.size()) {
                continue;
            }
            SessionPacket packet{};
            if (decodeSession(datagram.bytes.data(), datagram.size, packet) != DecodeStatus::ok) {
                continue;
            }
            if (packet.type == SessionType::welcome && packet.nonce == nonce_ && id_ == 0) {
                id_ = packet.sessionId;
                nextProbe_ = now;
            } else if (packet.type == SessionType::heartbeatReply && packet.sessionId == id_ &&
                       packet.sequence > newestReply_ && packet.sequence <= probeSequence_) {
                newestReply_ = packet.sequence;
                round_ = packet.roundId;
                if (question_ != packet.questionId && packet.questionId != 0) {
                    std::cout << "quiz_question=" << packet.questionId << " input=A/B/C or left_click" << std::endl;
                }
                question_ = packet.questionId;
                deadline_ = now + sessionTimeout;
                if (!connected_) {
                    connected_ = true;
                    ++connections_;
                    nextInput_ = now;
                    std::cout << "client_session=connected id=" << id_ << std::endl;
                }
            }
        }
    }

    SessionSocket socket_;
    sockaddr_in host_;
    Clock::time_point start_{Clock::now()};
    Clock::time_point deadline_{};
    Clock::time_point nextProbe_{};
    Clock::time_point nextInput_{};
    std::uint64_t nonce_ = 0;
    std::uint64_t id_ = 0;
    std::uint64_t probeSequence_ = 0;
    std::uint64_t inputSequence_ = 0;
    std::uint64_t newestReply_ = 0;
    std::uint64_t answerSequence_ = 0;
    std::uint64_t round_ = 0;
    std::uint64_t question_ = 0;
    std::uint64_t connections_ = 0;
    std::uint64_t sent_ = 0;
    std::uint64_t sendErrors_ = 0;
    bool connected_ = false;
};

int run(const Options& options)
{
    ClientLink link(options);
    std::optional<client::EvdevInput> devices;
    if (!options.scripted) {
        devices.emplace(options.keyboard, options.mouse);
    }
    // Acceptance trace moves and fires toward the default P1 spawn in normalized arena coordinates.
    const InputState testInput{InputState::left | InputState::fire, 10923, 32768};
    const auto stopAt = options.duration > 0s ? Clock::now() + options.duration : Clock::time_point::max();
    while (!diagnostic::stopRequested && Clock::now() < stopAt) {
        if (devices) {
            devices->refresh(Clock::now());
        }
        link.service(Clock::now(), devices ? devices->snapshot() : testInput,
                     devices ? devices->takeQuizChoice() : 0);
        const auto inputs = devices ? devices->descriptors() : std::array<pollfd, 2>{{{-1, 0, 0}, {-1, 0, 0}}};
        std::array<pollfd, 3> descriptors{{{link.fd(), POLLIN, 0}, inputs[0], inputs[1]}};
        const auto remaining = std::min(link.wakeAt(), stopAt) - Clock::now();
        const auto wait = std::clamp(std::chrono::ceil<std::chrono::milliseconds>(remaining), 0ms, 200ms);
        const auto ready = poll(descriptors.data(), descriptors.size(), static_cast<int>(wait.count()));
        if (ready < 0 && errno != EINTR) {
            std::perror("poll Client");
            return 1;
        }
        if (ready > 0 && devices) {
            devices->process(descriptors[1].revents, descriptors[2].revents);
        }
    }
    if (devices) {
        devices->printSummary();
    }
    return link.printSummary() ? 0 : 1;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        usage();
        return 0;
    }
    Options options;
    if (!parse(argc, argv, options)) {
        usage();
        return 2;
    }
    if (!eos::diagnostic::installStopHandlers()) {
        std::perror("sigaction");
        return 1;
    }
    try {
        return run(options);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
