#pragma once

#include <optional>
#include <memory>
#include <atomic>

#include "tcpkit/detail/Backend.h"
#include "tcpkit/TcpSocket.h"
#include "tcpkit/TcpError.h"
#include "tcpkit/TcpCancelToken.h"

namespace tcpkit {

class TcpListener {
public:
    TcpListener() = default;
    ~TcpListener() = default;
    
    bool listen(const char* port);
    bool listen(std::string_view port);
    std::optional<TcpSocket> accept();
    std::optional<TcpSocket> accept(int timeoutMs);
    std::optional<TcpSocket> accept(const TcpCancelToken* cancel);
    std::optional<TcpSocket> accept(int timeoutMs, const TcpCancelToken* cancel);
    void close();

    inline TcpError lastError() const { return lastError_; }
    std::string lastErrorMessage() const;
    inline std::string port() const { return port_; }

    TcpListener(const TcpListener&) = delete;
    TcpListener& operator=(const TcpListener&) = delete;
    TcpListener(TcpListener&&) noexcept = default;
    TcpListener& operator=(TcpListener&&) noexcept = default;

private:
    void onError();

    Backend::SocketPtr listeningSocket_;
    TcpError lastError_;
    std::string port_;
    std::atomic_bool shutdown_ = false;
};

} // namespace tcpkit
