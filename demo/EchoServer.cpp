#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <algorithm>
#include <csignal>

#include "tcpkit/TcpContext.h"
#include "tcpkit/TcpListener.h"
#include "tcpkit/TcpSocket.h"
#include "tcpkit/TcpCancelToken.h"

static volatile std::sig_atomic_t g_sigint = 0;
static tcpkit::TcpCancelToken g_tcpCancel;
static std::mutex g_logMutex;

void signal_handler(int signal_num) {
    if (signal_num == SIGINT) {
        g_sigint = 1;
    }
}

static void requestShutdown() {
    g_tcpCancel.cancel();
}

static void logLine(const std::string& s) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    std::cout << s << std::endl;
}

// Simple thread-safe queue of sockets
class SocketQueue {
public:
    void push(tcpkit::TcpSocket&& sock) {
        std::lock_guard<std::mutex> lock(mutex_);
        sockQueue_.push(std::move(sock));
        condition_.notify_one();
    }

    std::optional<tcpkit::TcpSocket> pop(std::atomic<bool>& running) {
        std::unique_lock<std::mutex> lock(mutex_);
        condition_.wait(lock, [this, &running]() {
            return !sockQueue_.empty() || !running.load();
        });

        if (sockQueue_.empty()) {
            return std::nullopt;
        }

        tcpkit::TcpSocket sock = std::move(sockQueue_.front());
        sockQueue_.pop();
        return sock;
    }

    void notifyAll() {
        condition_.notify_all();
    }

private:
    std::queue<tcpkit::TcpSocket> sockQueue_;
    std::mutex mutex_;
    std::condition_variable condition_;
};

static void echoClient(tcpkit::TcpSocket sock) {
    const int sendTimeoutMs = 5000;
    sock.setRecvTimeout(tcpkit::INFINITE_TIMEOUT);
    sock.setSendTimeout(sendTimeoutMs);

    constexpr int charLimit = 20;
    char buffer[charLimit + 1];

    while (!g_tcpCancel.isCancelled()) {
        std::fill(std::begin(buffer), std::end(buffer), 0);
        int msgLen = 0;

        tcpkit::TcpSocket::Status status = sock.recvMessage(buffer, charLimit, msgLen, &g_tcpCancel);
        if (status == tcpkit::TcpSocket::Status::OK) {
            if (msgLen < 0) msgLen = 0;
            if (msgLen > charLimit) msgLen = charLimit;

            buffer[msgLen] = '\0';
            std::string msg(buffer, static_cast<std::size_t>(msgLen));
            logLine("[server] recv " + std::to_string(msgLen) + " bytes: " + msg);

            // Echo bytes back
            tcpkit::TcpSocket::Status sendStatus = sock.sendMessage(msg.data(), msg.size(), &g_tcpCancel);
            if (sendStatus != tcpkit::TcpSocket::Status::OK) {
                return;
            }

            logLine("[server] echoed " + std::to_string(msgLen) + " bytes");
            continue;
        } else if (status == tcpkit::TcpSocket::Status::CLOSED) {
            logLine("[server] client disconnected");
            return;
        } else if (status == tcpkit::TcpSocket::Status::CANCELLED) {
            logLine("[server] recv cancelled (shutdown)");
            return;
        }

        // TIMED_OUT/ERROR -> end session
        return;
    }
}

static void workerLoop(SocketQueue& q, std::atomic<bool>& running) {
    while (running.load()) {
        std::optional<tcpkit::TcpSocket> sockOpt = q.pop(running);
        if (!sockOpt.has_value()) {
            break;
        }

        echoClient(std::move(sockOpt.value()));
    }
}

int main(int argc, char* argv[]) {
    std::signal(SIGINT, signal_handler);

    constexpr int argCount = 1;
    if (argc != (argCount + 1)) {
        std::cout << "Usage: server <port>\n";
        return 1;
    }

    const std::string port = argv[1];

    tcpkit::TcpError tcpError;
    std::optional<tcpkit::TcpContext> ctxOpt = tcpkit::TcpContext::create(&tcpError);
    if (!ctxOpt.has_value()) {
        std::cout << "TcpContext error: " << tcpError.getMsg() << "\n";
        return 1;
    }

    tcpkit::TcpListener listener;
    if (!listener.listen(port)) {
        std::cout << "Listen error: " << listener.lastErrorMessage() << "\n";
        return 1;
    }

    const unsigned int workerCount = std::max(2u, std::thread::hardware_concurrency());

    std::atomic<bool> running(true);
    SocketQueue queue;

    std::vector<std::thread> workers;
    workers.reserve(workerCount);
    for (unsigned int i = 0; i < workerCount; ++i) {
        workers.emplace_back(workerLoop, std::ref(queue), std::ref(running));
    }

    std::cout << "Echo server listening on port " << port
              << " with " << workerCount << " workers.\n"
              << "Press Ctrl+C to stop.\n";

    while (!g_tcpCancel.isCancelled()) {
        if (g_sigint) {
            requestShutdown();
            break;
        }

        const int acceptTimeoutMs = 250;
        std::optional<tcpkit::TcpSocket> clientOpt =
            listener.accept(acceptTimeoutMs, &g_tcpCancel);

        if (!clientOpt.has_value()) {
            const tcpkit::TcpError& err = listener.lastError();
            if (err.code() == tcpkit::TcpError::Code::TIMED_OUT) {
                continue;
            }
            if (err.code() == tcpkit::TcpError::Code::CANCELLED) {
                break;
            }
            std::cout << listener.lastErrorMessage() << "\n";
            continue;
        }

        queue.push(std::move(clientOpt.value()));
    }

    std::cout << "Shutting down: stopping workers..." << std::endl;
    requestShutdown();
    running.store(false);
    queue.notifyAll();
    for (std::thread& t : workers) t.join();
    std::cout << "Shutdown complete." << std::endl;
    return 0;
}
