#pragma once

// Minimal assertion helpers shared by the guard-test translation units.
// A failed expectation throws; main() reports the message and exits non-zero.

#include <chrono>
#include <stdexcept>
#include <thread>

namespace lrp::tests
{
    inline void Expect(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    template <typename T>
    void ExpectEqual(const T& actual, const T& expected, const char* message)
    {
        if (!(actual == expected))
            throw std::runtime_error(message);
    }

    template <typename TPredicate>
    void WaitUntil(TPredicate predicate, std::chrono::milliseconds timeout, const char* message)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (predicate())
                return;

            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        if (!predicate())
            throw std::runtime_error(message);
    }
}
