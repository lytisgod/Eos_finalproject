#pragma once

#include <unistd.h>
#include <utility>

namespace eos {

class FileDescriptor {
public:
    FileDescriptor() = default;
    explicit FileDescriptor(int value) : value_(value) {}
    ~FileDescriptor() { close(); }

    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;

    FileDescriptor(FileDescriptor&& other) noexcept : value_(std::exchange(other.value_, -1)) {}
    FileDescriptor& operator=(FileDescriptor&& other) noexcept
    {
        if (this != &other) {
            close();
            value_ = std::exchange(other.value_, -1);
        }
        return *this;
    }

    int get() const { return value_; }
    explicit operator bool() const { return value_ >= 0; }

private:
    void close()
    {
        if (value_ >= 0) {
            ::close(value_);
        }
    }

    int value_ = -1;
};

}  // namespace eos
