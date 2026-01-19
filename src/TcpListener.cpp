#include "tcpkit/TcpListener.h"

#include <chrono>

namespace tcpkit {

bool TcpListener::listen(const char* port)
{
    port_ = port ? port : "";
    shutdown_.store(false);
    listeningSocket_ = Backend::listen(port, &lastError_);
    return static_cast<bool>(listeningSocket_);
}

bool TcpListener::listen(std::string_view port)
{
    return listen(port.data());
}

std::optional<TcpSocket> TcpListener::accept() {
    return accept(INFINITE_TIMEOUT, nullptr);
}

std::optional<TcpSocket> TcpListener::accept(int timeoutMs)
{
    auto clientSocket = Backend::accept(listeningSocket_, timeoutMs, &lastError_);
    if (!clientSocket) {
        return std::nullopt;
    }

    return TcpSocket(std::move(clientSocket));
}

std::optional<TcpSocket> TcpListener::accept(const TcpCancelToken* cancel)
{
    return accept(INFINITE_TIMEOUT, cancel);
}

std::optional<TcpSocket> TcpListener::accept(int timeoutMs, const TcpCancelToken* cancel)
{
    constexpr int sliceMs = 20;
    auto start = std::chrono::steady_clock::now();

    while (!shutdown_.load() && !(cancel && cancel->isCancelled())) {
        int timeout = sliceMs;

        if (timeoutMs >= 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start
            ).count();

            if (elapsed >= timeoutMs) {
                if (cancel && cancel->isCancelled())
                    lastError_.set(TcpError::Code::CANCELLED, TcpError::Operation::ACCEPT, 0);
                else
                    lastError_.set(TcpError::Code::TIMED_OUT, TcpError::Operation::ACCEPT, 0);
                return std::nullopt;
            }

            timeout = std::min(sliceMs, timeoutMs - (int)elapsed);
            if (timeout <= 0) timeout = 1;
        }

        auto client = Backend::accept(listeningSocket_, timeout, &lastError_);
        if (client) { 
            return TcpSocket(std::move(client));
        } else if (lastError_.code() == TcpError::Code::TIMED_OUT) { 
            continue;
        } else {
            return std::nullopt;
        }
    }

    lastError_.set(TcpError::Code::CANCELLED, TcpError::Operation::ACCEPT, 0);
    return std::nullopt;
}

void TcpListener::close() {
    shutdown_.store(true);
    listeningSocket_.reset();
}

std::string TcpListener::lastErrorMessage() const
{
    std::string errMsg = lastError_.getMsg();
    if (!port_.empty()) {
        errMsg += " Port: " + port_;
    }

    return errMsg;
}

void TcpListener::onError() 
{

}

} // namespace tcpkit
