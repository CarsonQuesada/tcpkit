#include "tcpkit/TcpSocket.h"

#include <chrono>
#include <algorithm>
#include <cstring>

#include "tcpkit/TcpHeader.h"
#include "tcpkit/TcpError.h"

namespace tcpkit {

constexpr int MAX_MESSAGE_SIZE = 10 * 1024 * 1024; // 10 MB

TcpSocket::~TcpSocket() {
    close();
}

TcpSocket::Status TcpSocket::sendAll(const char *data, int length)
{
    lastError_.clear();
    if (!socketPtr_) {
        lastError_.set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::SEND, 0);
        lastError_.setTransportStatus(length, 0);
        return Status::ERROR;
    }

    const int requested = length;
    int sentTotal = 0;

    while (length > 0) {
        int sentBytes = Backend::sendSome(*socketPtr_, data, length, &lastError_);
        if (sentBytes <= 0) {
            lastError_.setTransportStatus(requested, sentTotal);
            switch(lastError_.code()) {
                case TcpError::Code::CONNECTION_CLOSED:
                case TcpError::Code::CONNECTION_RESET:  return Status::CLOSED;
                case TcpError::Code::TIMED_OUT:         return Status::TIMED_OUT;
                case TcpError::Code::WOULD_BLOCK: 
                    if (sendTimeoutMs_ > 0)
                        return Status::TIMED_OUT;
                default:                                return Status::ERROR;
            }
        }

        sentTotal += sentBytes;
        data += sentBytes;
        length -= sentBytes;
    }

    return Status::OK;
}

TcpSocket::Status TcpSocket::sendAll(const char* data, int length, const TcpCancelToken* cancel)
{
    lastError_.clear();
    constexpr int sliceMs = 20;

    if (!socketPtr_) {
        lastError_.set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::SEND, 0);
        lastError_.setTransportStatus(length, 0);
        return Status::ERROR;
    }

    const int requested = length;
    int sentTotal = 0;
    auto start = std::chrono::steady_clock::now();

    while (length > 0 && !(cancel && cancel->isCancelled())) {
        int timeout = sliceMs;

        if (sendTimeoutMs_ >= 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start
            ).count();

            if (elapsed >= sendTimeoutMs_) {
                lastError_.setTransportStatus(requested, sentTotal);
                if (cancel && cancel->isCancelled()) {
                    lastError_.set(TcpError::Code::CANCELLED, TcpError::Operation::SEND, 0);
                    return Status::CANCELLED;
                } else {
                    lastError_.set(TcpError::Code::TIMED_OUT, TcpError::Operation::SEND, 0);
                    return Status::TIMED_OUT;
                }
            }

            timeout = std::min(sliceMs, sendTimeoutMs_ - (int)elapsed);
            if (timeout <= 0) timeout = 1;
        }

        int sentBytes = Backend::sendSome(*socketPtr_, data, length, timeout, &lastError_);
        if (sentBytes > 0) {
            sentTotal += sentBytes;
            data += sentBytes;
            length -= sentBytes;
            continue;
        }
        if (sentBytes == 0) {
            return Status::ERROR;
        }

        lastError_.setTransportStatus(requested, sentTotal);

        switch (lastError_.code()) {
            case TcpError::Code::TIMED_OUT:
            case TcpError::Code::WOULD_BLOCK:
                continue;
            case TcpError::Code::CONNECTION_CLOSED:
            case TcpError::Code::CONNECTION_RESET:
                return Status::CLOSED;
            default:
                return Status::ERROR;
        }
    }

    if (length == 0) {
        return Status::OK;
    }

    lastError_.set(TcpError::Code::CANCELLED, TcpError::Operation::SEND, 0);
    lastError_.setTransportStatus(requested, sentTotal);
    return Status::CANCELLED;
}

TcpSocket::Status TcpSocket::sendMessage(const char* data, int length)
{
    lastError_.clear();
    if (length < 0 || length > MAX_MESSAGE_SIZE) 
        return Status::ERROR;

    std::uint8_t header[TcpHeader::SIZE];
    std::memcpy(header, TcpHeader::MAGIC, 4);

    uint32_t netLen = Backend::host2Net32(static_cast<uint32_t>(length));
    std::memcpy(header + 4, &netLen, 4);

    Status status = sendAll(reinterpret_cast<const char*>(header), TcpHeader::SIZE);
    if (status != Status::OK) 
        return status;

    return sendAll(data, length);
}

TcpSocket::Status TcpSocket::sendMessage(const char* data, int length, const TcpCancelToken* cancel)
{
    lastError_.clear();
    if (length < 0 || length > MAX_MESSAGE_SIZE) 
        return Status::ERROR;

    std::uint8_t header[TcpHeader::SIZE];
    std::memcpy(header, TcpHeader::MAGIC, 4);

    uint32_t netLen = Backend::host2Net32(static_cast<uint32_t>(length));
    std::memcpy(header + 4, &netLen, 4);

    Status status = sendAll(reinterpret_cast<const char*>(header), TcpHeader::SIZE, cancel);
    if (status != Status::OK) 
        return status;

    return sendAll(data, length, cancel);
}

TcpSocket::Status TcpSocket::recvAll(char* buffer, int length)
{
    lastError_.clear();
    if (!socketPtr_) {
        lastError_.set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::RECV, 0);
        lastError_.setTransportStatus(length, 0);
        return Status::ERROR;
    }

    const int requested = length;
    int receivedTotal = 0;

    while (length > 0) {
        int bytesReceived = Backend::recvSome(*socketPtr_, buffer, length, &lastError_);
        if (bytesReceived == 0) {
            lastError_.setTransportStatus(requested, receivedTotal);
            if (lastError_.code() == TcpError::Code::CONNECTION_CLOSED) {
                return Status::CLOSED;
            } else {
                return Status::ERROR;
            }
        } else if (bytesReceived < 0) {
            lastError_.setTransportStatus(requested, receivedTotal);
            switch(lastError_.code()) {
                case TcpError::Code::CONNECTION_RESET: return Status::CLOSED;
                case TcpError::Code::TIMED_OUT: return Status::TIMED_OUT;
                case TcpError::Code::WOULD_BLOCK: 
                if (recvTimeoutMs_ > 0)
                     return Status::TIMED_OUT;
                default: return Status::ERROR;
            }
        }

        receivedTotal += bytesReceived;
        buffer += bytesReceived;
        length -= bytesReceived;
    }

    return Status::OK;
}

TcpSocket::Status TcpSocket::recvAll(char* buffer, int length, const TcpCancelToken* cancel)
{
    lastError_.clear();
    constexpr int sliceMs = 20;

    if (!socketPtr_) {
        lastError_.set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::RECV, 0);
        lastError_.setTransportStatus(length, 0);
        return Status::ERROR;
    }

    const int requested = length;
    int receivedTotal = 0;
    auto start = std::chrono::steady_clock::now();

    while (length > 0 && !(cancel && cancel->isCancelled())) {
        int timeout = sliceMs;

        if (recvTimeoutMs_ >= 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start
            ).count();

            if (elapsed >= recvTimeoutMs_) {
                lastError_.setTransportStatus(requested, receivedTotal);
                if (cancel && cancel->isCancelled()) {
                    lastError_.set(TcpError::Code::CANCELLED, TcpError::Operation::RECV, 0);
                    return Status::CANCELLED;
                } else {
                    lastError_.set(TcpError::Code::TIMED_OUT, TcpError::Operation::RECV, 0);
                    return Status::TIMED_OUT;
                }
            }


            timeout = std::min(sliceMs, recvTimeoutMs_ - (int)elapsed);
            if (timeout <= 0) timeout = 1;
        }
    
        int bytesReceived = Backend::recvSome(*socketPtr_, buffer, length, timeout, &lastError_);

        if (bytesReceived > 0) {
            receivedTotal += bytesReceived;
            buffer += bytesReceived;
            length -= bytesReceived;
            continue;
        }

        lastError_.setTransportStatus(requested, receivedTotal);
        switch(lastError_.code()) {
            case TcpError::Code::CONNECTION_CLOSED:
            case TcpError::Code::CONNECTION_RESET: return Status::CLOSED;
            case TcpError::Code::TIMED_OUT:
            case TcpError::Code::WOULD_BLOCK: continue;
            default: return Status::ERROR; 
        }
    }

    if (length == 0) {
        return Status::OK;
    }

    lastError_.set(TcpError::Code::CANCELLED, TcpError::Operation::RECV, 0);
    lastError_.setTransportStatus(requested, receivedTotal);
    return Status::CANCELLED;
}

TcpSocket::Status TcpSocket::recvMessage(char* buffer, int capacity, int& outLen)
{
    lastError_.clear();
    outLen = 0;
    if (capacity < 0) {
        lastError_.set(TcpError::Code::INVALID_ARGUMENT, TcpError::Operation::RECV, 0);
        return Status::ERROR;
    }

    uint8_t header[TcpHeader::SIZE];
    Status status = recvAll(reinterpret_cast<char*>(header), TcpHeader::SIZE);
    if (status != Status::OK)
        return status;

    if (memcmp(header,  TcpHeader::MAGIC, 4) != 0) {
        close();
        lastError_.set(TcpError::Code::INVALID_HEADER, TcpError::Operation::RECV, 0);
        return Status::ERROR;
    }
    uint32_t netLen;
    std::memcpy(&netLen, header + 4, 4);
    uint32_t messageLen = Backend::net2Host32(netLen);
    if (messageLen > MAX_MESSAGE_SIZE) {
        close();
        lastError_.set(TcpError::Code::PROTOCOL_ERROR, TcpError::Operation::RECV, 0);
        return Status::ERROR;
    }
    if (messageLen > (uint32_t)capacity) {
        lastError_.set(TcpError::Code::BUFFER_TOO_SMALL, TcpError::Operation::RECV, 0);
        return Status::ERROR;
    }

    if (messageLen == 0) { 
        outLen = 0; 
        return Status::OK; 
    }
    status = recvAll(buffer, (int)messageLen);
    if (status == Status::OK)
        outLen = (int)messageLen;

    return status;
}

TcpSocket::Status TcpSocket::recvMessage(char* buffer, int capacity, int& outLen, const TcpCancelToken* cancel)
{
    lastError_.clear();
    outLen = 0;
    if (capacity < 0) {
        lastError_.set(TcpError::Code::INVALID_ARGUMENT, TcpError::Operation::RECV, 0);
        return Status::ERROR;
    }

    uint8_t header[TcpHeader::SIZE];
    Status status = recvAll(reinterpret_cast<char*>(header), TcpHeader::SIZE, cancel);
    if (status != Status::OK)
        return status;

    if (memcmp(header,  TcpHeader::MAGIC, 4) != 0) {
        close();
        lastError_.set(TcpError::Code::INVALID_HEADER, TcpError::Operation::RECV, 0);
        return Status::ERROR;
    }
    uint32_t netLen;
    std::memcpy(&netLen, header + 4, 4);
    uint32_t messageLen = Backend::net2Host32(netLen);
    if (messageLen > MAX_MESSAGE_SIZE) {
        close();
        lastError_.set(TcpError::Code::PROTOCOL_ERROR, TcpError::Operation::RECV, 0);
        return Status::ERROR;
    }
    if (messageLen > (uint32_t)capacity) {
        lastError_.set(TcpError::Code::BUFFER_TOO_SMALL, TcpError::Operation::RECV, 0);
        return Status::ERROR;
    }

    if (messageLen == 0) { 
        outLen = 0; 
        return Status::OK; 
    }
    status = recvAll(buffer, (int)messageLen, cancel);
    if (status == Status::OK)
        outLen = (int)messageLen;

    return status;
}

void TcpSocket::close() noexcept {
    if (socketPtr_) {
        socketPtr_.reset();
    }
}

bool TcpSocket::setRecvTimeout(int recvMs)
{
    lastError_.clear();

    if (!socketPtr_) {
        lastError_.set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::SETSOCKOPT, 0);
        return false;
    }
    bool success = Backend::setRecvTimeout(*socketPtr_, recvMs, &lastError_);
    if (success)
        recvTimeoutMs_ = recvMs;
        
    return success;
}

bool TcpSocket::setSendTimeout(int sendMs)
{
    lastError_.clear();

    if (!socketPtr_) {
        lastError_.set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::SETSOCKOPT, 0);
        return false;
    }
    bool success = Backend::setRecvTimeout(*socketPtr_, sendMs, &lastError_);
    if (success)
        sendTimeoutMs_ = sendMs;
        
    return success;
}

bool TcpSocket::clearTimeouts()
{
    if(!setRecvTimeout(INFINITE_TIMEOUT))
        return false;
    if(!setSendTimeout(INFINITE_TIMEOUT))
        return false;
        
    return true;
}

std::string TcpSocket::lastErrorMessage() const
{
    std::string errMsg = lastError_.getMsg();
    if (!ipAddress_.empty() && !port_.empty()) {
        errMsg += " Address: " + ipAddress_ + " Port: " + port_;
    }

    return errMsg;
}

std::optional<TcpSocket> TcpSocket::connect(const char *address, const char* port, TcpError* error)
{
    return connect(address, port, INFINITE_TIMEOUT, nullptr, error);
}

std::optional<TcpSocket> TcpSocket::connect(const char *address, const char* port, int timeoutMs, TcpError* error)
{
    return connect(address, port, timeoutMs, nullptr, error);
}

std::optional<TcpSocket> TcpSocket::connect(const char *address, const char* port, const TcpCancelToken* cancel, TcpError* error)
{
    return connect(address, port, INFINITE_TIMEOUT, cancel, error);
}

std::optional<TcpSocket> TcpSocket::connect(const char *address, const char* port, int timeoutMs, const TcpCancelToken* cancel, TcpError* error)
{
    constexpr int sliceMs = 20;

    if (error)
        error->clear();

    auto clientSock = Backend::connectBegin(address, port, error);
    if (!clientSock) {
        return std::nullopt;
    }

    auto start = std::chrono::steady_clock::now();

    while (!(cancel && cancel->isCancelled())) {
        int timeout = sliceMs;

        if (timeoutMs >= 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start
            ).count();

            if (elapsed >= timeoutMs) {
                if (error) {
                    if (cancel && cancel->isCancelled())
                        error->set(TcpError::Code::CANCELLED, TcpError::Operation::CONNECT, 0);
                    else
                        error->set(TcpError::Code::TIMED_OUT, TcpError::Operation::CONNECT, 0);
                }
                return std::nullopt;
            }

            timeout = std::min(sliceMs, timeoutMs - (int)elapsed);
            if (timeout <= 0) timeout = 1;
        }

        TcpError::Code code = Backend::connectWait(*clientSock, timeout, error);
        if (code == TcpError::Code::TIMED_OUT) {
            continue;
        } else if (code == TcpError::Code::NONE) {
            break;
        } else {
            return std::nullopt;
        }
    }

    if (cancel && cancel->isCancelled()) {
        if (error)
            error->set(TcpError::Code::CANCELLED, TcpError::Operation::CONNECT, 0);
        return std::nullopt;
    }

    bool success = Backend::connectFinish(*clientSock, error);
    if (!success) {
        return std::nullopt;
    }

    TcpSocket client = TcpSocket(std::move(clientSock));
    client.ipAddress_ = address;
    client.port_ = port;
    return client;
}

std::optional<TcpSocket> TcpSocket::connect(std::string_view address, std::string_view port, TcpError* error) 
{
    return connect(address.data(), port.data(), INFINITE_TIMEOUT, nullptr, error);
}

std::optional<TcpSocket> TcpSocket::connect(std::string_view address, std::string_view port, int timeoutMs, TcpError* error) 
{
    return connect(address.data(), port.data(), timeoutMs, nullptr, error);
}

std::optional<TcpSocket> TcpSocket::connect(std::string_view address, std::string_view port, const TcpCancelToken* cancel, TcpError* error) 
{
    return connect(address.data(), port.data(), INFINITE_TIMEOUT, cancel, error);
}

std::optional<TcpSocket> TcpSocket::connect(std::string_view address, std::string_view port, int timeoutMs, const TcpCancelToken* cancel, TcpError* error) 
{
    return connect(address.data(), port.data(), timeoutMs, cancel, error);
}

void TcpSocket::onError()
{
    // maybe check and set disconnect
}

} // namespace tcpkit
