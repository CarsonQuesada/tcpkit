#pragma once

#include <optional>
#include <memory>

#include "tcpkit/TcpError.h"
#include "tcpkit/detail/Backend.h"

namespace tcpkit {

class TcpContext {
public:
    ~TcpContext() = default;

    static std::optional<TcpContext> create(TcpError* error = nullptr);
    inline bool initialized() const { return Backend::isInitialized(); }

    TcpContext(TcpContext&&) noexcept = default;
    TcpContext& operator=(TcpContext&&) noexcept = default;
    
private:
    TcpContext() {}
    struct Cleanup {
        void operator()(int*) const noexcept { Backend::cleanup(); }
    };
    std::unique_ptr<int, Cleanup> token_{nullptr};
};

} // namespace tcpkit
