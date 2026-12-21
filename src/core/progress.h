#pragma once
#include <atomic>

namespace core {
struct Progress {
    std::atomic<float> done{0};
    std::atomic<bool> cancel{false};
};
}
