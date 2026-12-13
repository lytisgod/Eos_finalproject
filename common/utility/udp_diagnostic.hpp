#pragma once

#include "common/utility/diagnostic_cli.hpp"
#include "common/utility/file_descriptor.hpp"

#include <arpa/inet.h>

namespace eos::diagnostic {

using eos::FileDescriptor;

inline bool makeAddress(const char* ip, std::uint16_t port, sockaddr_in& address)
{
    address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    return inet_pton(AF_INET, ip, &address.sin_addr) == 1;
}

}  // namespace eos::diagnostic
