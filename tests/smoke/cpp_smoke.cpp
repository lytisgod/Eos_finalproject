#include <chrono>
#include <climits>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {

using Clock = std::chrono::steady_clock;

std::uint32_t runWorkload(std::uint32_t state, std::uint32_t iterations)
{
    for (std::uint32_t iteration = 0; iteration < iterations; ++iteration) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
    }
    return state;
}

void benchmark()
{
    constexpr std::uint32_t iterations = 50'000'000;
    constexpr std::uint32_t runs = 5;
    std::cout << "run,iterations,elapsed_ms,checksum\n" << std::fixed << std::setprecision(3);
    for (std::uint32_t run = 1; run <= runs; ++run) {
        const auto start = Clock::now();
        const auto checksum = runWorkload(run, iterations);
        const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start);
        std::cout << run << ',' << iterations << ',' << elapsed.count() << ',' << checksum << '\n';
    }
}

}  // namespace

int main(int argc, char* argv[])
{
    static_assert(__cplusplus >= 201703L, "C++17 is required");

    if (argc == 2 && std::string_view(argv[1]) == "--benchmark") {
        benchmark();
        return 0;
    }
    if (argc != 1) {
        std::cerr << "Usage: cpp_smoke [--benchmark]\n";
        return 2;
    }

    constexpr std::uint32_t expected = 0x1255994f;
    const auto checksum = runWorkload(1, 4);
    const bool passed = checksum == expected;
    std::cout << "cxx_standard=" << __cplusplus << '\n'
              << "pointer_bits=" << sizeof(void*) * CHAR_BIT << '\n'
              << "checksum=" << checksum << '\n'
              << "status=" << (passed ? "PASS" : "FAIL") << '\n';
    return passed ? 0 : 1;
}
