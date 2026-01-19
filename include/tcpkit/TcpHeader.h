#pragma once

#include <cstdint>

namespace tcpkit {

struct TcpHeader {
    static constexpr std::size_t SIZE = 8;
    static constexpr char MAGIC[4] = {'T','C','P','K'};
};

} // namespace tcpkit