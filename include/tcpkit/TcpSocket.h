#pragma once

#include <optional>

#include "tcpkit/detail/Backend.h"
#include "tcpkit/TcpCancelToken.h"

namespace tcpkit {

class TcpSocket {
public:
    friend class TcpListener;

    enum class Status : uint8_t { OK = 0, CLOSED, TIMED_OUT, CANCELLED, ERROR };

    ~TcpSocket();

    Status sendAll(const char* data, int length);
    Status sendAll(const char* data, int length, const TcpCancelToken* cancel);
    Status sendMessage(const char* data, int length);
    Status sendMessage(const char* data, int length, const TcpCancelToken* cancel);
    inline Status sendMessage(const std::string& data) {
        return sendMessage(data.data(), data.size());
    }
    inline Status sendMessage(const std::string& data, const TcpCancelToken* cancel) {
        return sendMessage(data.data(), data.size(), cancel);
    }

    Status recvAll(char* buffer, int length);
    Status recvAll(char* buffer, int length, const TcpCancelToken* cancel);
    Status recvMessage(char* buffer, int capacity, int& outLen);
    Status recvMessage(char* buffer, int capacity, int& outLen, const TcpCancelToken* cancel);

    void close() noexcept;

    bool setRecvTimeout(int recvMs);
    bool setSendTimeout(int sendMs);
    bool clearTimeouts();

    inline TcpError lastError() const { return lastError_; }
    std::string lastErrorMessage() const;

    static std::optional<TcpSocket> connect(const char* address, const char* port, TcpError* error = nullptr);
    static std::optional<TcpSocket> connect(const char* address, const char* port, int timeoutMs, TcpError* error = nullptr);
    static std::optional<TcpSocket> connect(const char* address, const char* port, const TcpCancelToken* cancel, TcpError* error = nullptr);
    static std::optional<TcpSocket> connect(const char* address, const char* port, int timeoutMs, const TcpCancelToken* cancel, TcpError* error = nullptr);
    static std::optional<TcpSocket> connect(std::string_view address, std::string_view port, TcpError* error = nullptr);
    static std::optional<TcpSocket> connect(std::string_view address, std::string_view port, int timeoutMs, TcpError* error = nullptr);
    static std::optional<TcpSocket> connect(std::string_view address, std::string_view port, const TcpCancelToken* cancel, TcpError* error = nullptr);
    static std::optional<TcpSocket> connect(std::string_view address, std::string_view port, int timeoutMs, const TcpCancelToken* cancel, TcpError* error = nullptr);

    TcpSocket(TcpSocket&&) noexcept = default;
    TcpSocket& operator=(TcpSocket&&) noexcept = default;
    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

private:
    explicit TcpSocket(Backend::SocketPtr socketPtr) : socketPtr_(std::move(socketPtr)) {}

    void onError();

    Backend::SocketPtr socketPtr_ = nullptr;
    TcpError lastError_;
    std::string ipAddress_;
    std::string port_;
    int sendTimeoutMs_ = INFINITE_TIMEOUT;
    int recvTimeoutMs_ = INFINITE_TIMEOUT;
};

} // namespace tcpkit
