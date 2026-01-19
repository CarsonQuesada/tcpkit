#pragma once

#include <atomic>

namespace tcpkit {

inline constexpr int INFINITE_TIMEOUT = -1;

struct TcpCancelToken {
    std::atomic_bool cancelled{false};

    inline void cancel() noexcept { cancelled.store(true, std::memory_order_relaxed); }
    inline bool isCancelled() const noexcept { return cancelled.load(std::memory_order_relaxed); }
};

} // namespace tcpkit
