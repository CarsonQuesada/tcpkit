#include "tcpkit/detail/Backend.h"

#include <sys/time.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <netdb.h>
#include <unistd.h>
#include <cerrno>
#include <mutex>
#include <atomic>

namespace tcpkit::Backend {

namespace {
    std::mutex g_posixInitMutex;
    std::atomic<int> g_posixRefCount{0};
    constexpr int INVALID_SOCKET = (-1);
    static constexpr int SEND_FLAGS =
    #ifdef MSG_NOSIGNAL
        MSG_NOSIGNAL;
    #else
        0;
    #endif

    static bool enableReuseAddr(int sock, TcpError* outError)
    {
        const int opt = 1;
        if (::setsockopt(sock, SOL_SOCKET, SO_REUSEADDR,
                        &opt, static_cast<socklen_t>(sizeof(opt))) != 0) {
            if (outError) {
                int err = errno;
                outError->set(TcpError::Code::SOCKET_OPTION_FAILED,
                            TcpError::Operation::SETSOCKOPT,
                            err);
            }
            return false;
        }
        return true;
    }

    static bool setNonBlocking(int sock, bool nonBlocking)
    {
        int flags = ::fcntl(sock, F_GETFL, 0);
        if (flags < 0) {
            return false;
        }

        if (nonBlocking)
            flags |= O_NONBLOCK;
        else
            flags &= ~O_NONBLOCK;

        return (::fcntl(sock, F_SETFL, flags) == 0);
    }

    static void freeAddrinfo(addrinfo* p) noexcept
    {
        if (p) ::freeaddrinfo(p);
    }
}

struct SocketHandle {
    int sock = -1;
};

void destroySocketHandle(SocketHandle* handle) noexcept
{
    if (!handle) return;
    closeSocket(*handle);
    delete handle;
}

bool startup(TcpError* outError) {
    std::lock_guard<std::mutex> lock(g_posixInitMutex);

    int current = g_posixRefCount.load(std::memory_order_relaxed);
    if (current > 0) {
        g_posixRefCount.fetch_add(1, std::memory_order_relaxed);
        if (outError) 
            outError->set(TcpError::Code::NONE, TcpError::Operation::STARTUP, 0);
        return true;
    }

    g_posixRefCount.store(1, std::memory_order_relaxed);
    if (outError) 
        outError->set(TcpError::Code::NONE, TcpError::Operation::STARTUP, 0);
    return true;
}

void cleanup() {
    std::lock_guard<std::mutex> lock(g_posixInitMutex);

    int current = g_posixRefCount.load(std::memory_order_relaxed);
    if (current <= 0) 
        return;

    current = g_posixRefCount.fetch_sub(1, std::memory_order_relaxed) - 1;
    if (current == 0) {
        return;
    }
}

bool isInitialized() {
    return g_posixRefCount.load(std::memory_order_relaxed) > 0;
}

void closeSocket(SocketHandle& handle) noexcept
{
    if (handle.sock != -1) {
        ::shutdown(handle.sock, SHUT_RDWR); // best effort; may fail for listener/unconnected 
        ::close(handle.sock);
        handle.sock = -1;
    }
}

int sendSome(SocketHandle& handle, const char* data, int length, TcpError* outError)
{
    if (handle.sock == INVALID_SOCKET) {
        if (outError)
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::SEND, 0);
        return -1;
    }

    if ((data == nullptr && length > 0) || length < 0) {
        if (outError)
            outError->set(TcpError::Code::INVALID_ARGUMENT, TcpError::Operation::SEND, 0);
        return -1;
    }

    ssize_t bytesSent = ::send(handle.sock, data, length, SEND_FLAGS);
    if (bytesSent < 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::SEND);
            outError->set(code, TcpError::Operation::SEND, err);
        }
        return -1;
    }

    return static_cast<int>(bytesSent);
}

int sendSome(SocketHandle& handle, const char* data, int length, int timeoutMs, TcpError* outError)
{
    if (handle.sock == INVALID_SOCKET) {
        if (outError)
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::SEND, 0);
        return -1;
    }

    if ((data == nullptr && length > 0) || length < 0) {
        if (outError)
            outError->set(TcpError::Code::INVALID_ARGUMENT, TcpError::Operation::SEND, 0);
        return -1;
    }

    fd_set writeSet;
    FD_ZERO(&writeSet);
    FD_SET(handle.sock, &writeSet);

    timeval tv;
    timeval* ptv = nullptr;
    if (timeoutMs >= 0) {
        tv.tv_sec  = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        ptv = &tv;
    }

    int result = ::select(handle.sock + 1, nullptr, &writeSet, nullptr, ptv);
    if (result == 0) {
        if (outError)
            outError->set(TcpError::Code::TIMED_OUT, TcpError::Operation::SEND, 0);
        return -1;
    }
    if (result < 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::SEND);
            outError->set(code, TcpError::Operation::SEND, err);
        }
        return -1;
    }

    ssize_t bytesSent = ::send(handle.sock, data, length, SEND_FLAGS);
    if (bytesSent < 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::SEND);
            outError->set(code, TcpError::Operation::SEND, err);
        }
        return -1;
    }

    return static_cast<int>(bytesSent);
}

int recvSome(SocketHandle& handle, char* buffer, int length, TcpError* outError)
{
    if (handle.sock == INVALID_SOCKET) {
        if (outError)
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::RECV, 0);
        return -1;
    }
    if ((buffer == nullptr && length > 0) || length < 0) {
        if (outError)
            outError->set(TcpError::Code::INVALID_ARGUMENT, TcpError::Operation::RECV, 0);
        return -1;
    }
    if (length == 0) {
        return 0;
    }

    ssize_t bytesReceived = ::recv(handle.sock, buffer, static_cast<size_t>(length), 0);
    if (bytesReceived < 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::RECV);
            outError->set(code, TcpError::Operation::RECV, err);
        }
        return -1;
    }
    if (bytesReceived == 0) {
        if (outError)
            outError->set(TcpError::Code::CONNECTION_CLOSED, TcpError::Operation::RECV, 0);
        return 0;
    }

    return static_cast<int>(bytesReceived);
}

int recvSome(SocketHandle& handle, char* buffer, int length, int timeoutMs, TcpError* outError)
{
    if (handle.sock == INVALID_SOCKET) {
        if (outError)
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::RECV, 0);
        return -1;
    }
    if ((buffer == nullptr && length > 0) || length < 0) {
        if (outError)
            outError->set(TcpError::Code::INVALID_ARGUMENT, TcpError::Operation::RECV, 0);
        return -1;
    }
    if (length == 0) {
        return 0;
    }

    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(handle.sock, &readSet);

    timeval tv;
    timeval* ptv = nullptr;
    if (timeoutMs >= 0) {
        tv.tv_sec  = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        ptv = &tv;
    }

    int result = ::select(handle.sock + 1, &readSet, nullptr, nullptr, ptv);
    if (result == 0) {
        if (outError)
            outError->set(TcpError::Code::TIMED_OUT, TcpError::Operation::RECV, 0);
        return -1;
    }
    if (result < 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::RECV);
            outError->set(code, TcpError::Operation::RECV, err);
        }
        return -1;
    }

    ssize_t bytesReceived = ::recv(handle.sock, buffer, static_cast<size_t>(length), 0);
    if (bytesReceived < 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::RECV);
            outError->set(code, TcpError::Operation::RECV, err);
        }
        return -1;
    }
    if (bytesReceived == 0) {
        if (outError)
            outError->set(TcpError::Code::CONNECTION_CLOSED, TcpError::Operation::RECV, 0);
        return 0;
    }

    return static_cast<int>(bytesReceived);
}

uint16_t host2Net16(uint16_t host16) { return htons(host16); }
uint16_t net2Host16(uint16_t net16)  { return ntohs(net16); }
uint32_t host2Net32(uint32_t host32) { return htonl(host32); }
uint32_t net2Host32(uint32_t net32)  { return ntohl(net32); }

bool setRecvTimeout(SocketHandle& handle, int recvMs, TcpError* outError)
{
    if (handle.sock == INVALID_SOCKET) {
        if (outError)
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::SETSOCKOPT, 0);
        return false;
    }

    int timeoutMs = (recvMs <= 0) ? 0 : recvMs;
    timeval tv;
    tv.tv_sec  = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;

    int result = ::setsockopt(handle.sock, SOL_SOCKET, SO_RCVTIMEO, &tv, static_cast<socklen_t>(sizeof(tv)));
    if (result != 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::SETSOCKOPT);
            outError->set(code, TcpError::Operation::SETSOCKOPT, err);
        }
        return false;
    }

    return true;
}

bool setSendTimeout(SocketHandle& handle, int sendMs, TcpError* outError)
{
    if (handle.sock == INVALID_SOCKET) {
        if (outError)
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::SETSOCKOPT, 0);
        return false;
    }

    int timeoutMs = (sendMs <= 0) ? 0 : sendMs;
    timeval tv;
    tv.tv_sec  = sendMs / 1000;
    tv.tv_usec = (sendMs % 1000) * 1000;

    int result = ::setsockopt(handle.sock, SOL_SOCKET, SO_RCVTIMEO, &tv, static_cast<socklen_t>(sizeof(tv)));
    if (result != 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::SETSOCKOPT);
            outError->set(code, TcpError::Operation::SETSOCKOPT, err);
        }
        return false;
    }

    return true;
}

SocketPtr listen(const char* port, TcpError* outError)
{
    if (!isInitialized()) {
        if (outError)
            outError->set(TcpError::Code::NOT_INITIALIZED, TcpError::Operation::LISTEN, 0);
        return {};
    }
    if (!port) {
        if (outError)
            outError->set(TcpError::Code::INVALID_ARGUMENT, TcpError::Operation::LISTEN, 0);
        return {};
    }

    addrinfo hints{};
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags    = AI_PASSIVE;

    addrinfo* list = nullptr;
    int gai = ::getaddrinfo(nullptr, port, &hints, &list);
    if (gai != 0) {
        if (outError)
            outError->set(TcpError::Code::RESOLVE_FAILED, TcpError::Operation::RESOLVE, gai);
        return {};
    }

    int listenerSock = INVALID_SOCKET;
    TcpError::Operation lastOp = TcpError::Operation::NONE;
    int lastNative = 0;
    TcpError::Code bestCode = TcpError::Code::NONE;

    for (addrinfo* ai = list; ai; ai = ai->ai_next) {
        listenerSock = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (listenerSock < 0) {
            lastOp = TcpError::Operation::SOCKET;
            lastNative = errno;
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            listenerSock = INVALID_SOCKET;
            continue;
        }

        if (!enableReuseAddr(listenerSock, outError)) {
            ::close(listenerSock);
            freeAddrinfo(list);
            return {};
        }

        if (::bind(listenerSock, ai->ai_addr, static_cast<socklen_t>(ai->ai_addrlen)) < 0) {
            lastOp = TcpError::Operation::BIND;
            lastNative = errno;
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            ::close(listenerSock);
            listenerSock = INVALID_SOCKET;
            continue;
        }

        if (::listen(listenerSock, SOMAXCONN) < 0) {
            lastOp = TcpError::Operation::LISTEN;
            lastNative = errno;
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            ::close(listenerSock);
            listenerSock = INVALID_SOCKET;
            continue;
        }

        break; // success
    }

    freeAddrinfo(list);

    if (listenerSock == INVALID_SOCKET) {
        if (outError)
            outError->set(bestCode, lastOp, lastNative);
        return {};
    }

    SocketPtr listener(new SocketHandle());
    listener->sock = listenerSock;
    if (outError)
        outError->set(TcpError::Code::NONE, TcpError::Operation::LISTEN, 0);
    return listener;
}

SocketPtr accept(const SocketPtr& listener, int timeoutMs, TcpError* outError)
{
    if (!isInitialized()) {
        if (outError)
            outError->set(TcpError::Code::NOT_INITIALIZED, TcpError::Operation::ACCEPT, 0);
        return {};
    }
    if (listener == nullptr || listener->sock == INVALID_SOCKET) {
        if (outError)
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::ACCEPT, 0);
        return {};
    }

    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(listener->sock, &readSet);

    timeval tv;
    timeval* ptv = nullptr;
    if (timeoutMs >= 0) {
        tv.tv_sec  = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        ptv = &tv;
    }

    int result = ::select(listener->sock + 1, &readSet, nullptr, nullptr, ptv);
    if (result == 0) {
        if (outError)
            outError->set(TcpError::Code::TIMED_OUT, TcpError::Operation::ACCEPT, 0);
        return {};
    }
    if (result < 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::ACCEPT);
            outError->set(code, TcpError::Operation::ACCEPT, err);
        }
        return {};
    }

    int clientSock = ::accept(listener->sock, nullptr, nullptr);
    if (clientSock < 0) {
        if (outError) {
            int err = errno;
            TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::ACCEPT);
            outError->set(code, TcpError::Operation::ACCEPT, err);
        }
        return {};
    }

    SocketPtr client(new SocketHandle());
    client->sock = clientSock;
    if (outError)
        outError->set(TcpError::Code::NONE, TcpError::Operation::ACCEPT, 0);
    return client;
}

// POSIX versions (assumes SocketHandle.sock is int; INVALID_SOCKET == -1)

SocketPtr connectBegin(const char* address, const char* port, TcpError* outError)
{
    if (!isInitialized()) {
        if (outError) 
            outError->set(TcpError::Code::NOT_INITIALIZED, TcpError::Operation::CONNECT, 0);
        return {};
    }
    if (!address || !port) {
        if (outError) 
            outError->set(TcpError::Code::INVALID_ARGUMENT, TcpError::Operation::CONNECT, 0);
        return {};
    }

    addrinfo hints{};
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* list = nullptr;
    int gai = ::getaddrinfo(address, port, &hints, &list);
    if (gai != 0) {
        if (outError) 
            outError->set(TcpError::Code::RESOLVE_FAILED, TcpError::Operation::RESOLVE, gai);
        return {};
    }

    int sock = INVALID_SOCKET;
    int lastNative = 0;
    TcpError::Operation lastOp = TcpError::Operation::NONE;
    TcpError::Code bestCode = TcpError::Code::NONE;

    for (addrinfo* ai = list; ai; ai = ai->ai_next) {
        sock = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock == INVALID_SOCKET) {
            lastOp = TcpError::Operation::SOCKET;
            lastNative = errno;
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            sock = INVALID_SOCKET;
            continue;
        }

        if (!setNonBlocking(sock, true)) {
            lastOp = TcpError::Operation::SETSOCKOPT;
            lastNative = errno;
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            ::close(sock);
            sock = INVALID_SOCKET;
            continue;
        }

        int rc = ::connect(sock, ai->ai_addr, static_cast<socklen_t>(ai->ai_addrlen));
        if (rc == 0) {
            SocketPtr socketPtr(new SocketHandle());
            socketPtr->sock = sock;
            if (outError) 
                outError->set(TcpError::Code::NONE, TcpError::Operation::CONNECT, 0);
            freeAddrinfo(list);
            return socketPtr;
        }

        int err = errno;
        if (err == EINPROGRESS || err == EALREADY) {
            // connect in progress - caller must wait/finish
            SocketPtr socketPtr(new SocketHandle());
            socketPtr->sock = sock;
            freeAddrinfo(list);
            return socketPtr;
        }

        // immediate failure
        lastOp = TcpError::Operation::CONNECT;
        lastNative = err;
        TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
        bestCode = TcpError::getPriorityCode(bestCode, code);

        ::close(sock);
        sock = INVALID_SOCKET;
    }

    freeAddrinfo(list);
    if (outError) 
        outError->set(bestCode, lastOp, lastNative);
    return {};
}

TcpError::Code connectWait(SocketHandle& handle, int timeoutMs, TcpError* outError)
{
    if (handle.sock == INVALID_SOCKET) {
        if (outError) outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::CONNECT, 0);
        return TcpError::Code::INVALID_HANDLE;
    }

    fd_set writeSet;
    FD_ZERO(&writeSet);
    FD_SET(handle.sock, &writeSet);

    fd_set exceptSet;
    FD_ZERO(&exceptSet);
    FD_SET(handle.sock, &exceptSet);

    timeval tv;
    timeval* ptv = nullptr;
    if (timeoutMs >= 0) {
        tv.tv_sec  = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        ptv = &tv;
    }

    int nfds = handle.sock + 1;
    int result = ::select(nfds, nullptr, &writeSet, &exceptSet, ptv);
    if (result == 0) {
        if (outError) outError->set(TcpError::Code::TIMED_OUT, TcpError::Operation::CONNECT, 0);
        return TcpError::Code::TIMED_OUT;
    }
    if (result < 0) {
        int err = errno;
        TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::CONNECT);
        if (outError) outError->set(code, TcpError::Operation::CONNECT, err);
        return code;
    }

    return TcpError::Code::NONE;
}

bool connectFinish(SocketHandle& handle, TcpError* outError)
{
    if (handle.sock == INVALID_SOCKET) {
        if (outError) 
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::CONNECT, 0);
        return false;
    }

    int soerr = 0;
    socklen_t optlen = static_cast<socklen_t>(sizeof(soerr));
    int rc = ::getsockopt(handle.sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soerr), &optlen);
    if (rc != 0) {
        int err = errno;
        TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::CONNECT);
        if (outError) 
            outError->set(code, TcpError::Operation::CONNECT, err);
        return false;
    }

    if (soerr != 0) {
        TcpError::Code code = translateNativeErrorCode(soerr, TcpError::Operation::CONNECT);
        if (outError) 
            outError->set(code, TcpError::Operation::CONNECT, soerr);
        return false;
    }

    // success: restore blocking mode
    if (!setNonBlocking(handle.sock, false)) {
        int err = errno;
        TcpError::Code code = translateNativeErrorCode(err, TcpError::Operation::CONNECT);
        if (outError) 
            outError->set(code, TcpError::Operation::CONNECT, err);
        return false;
    }

    if (outError) 
        outError->set(TcpError::Code::NONE, TcpError::Operation::CONNECT, 0);

    return true;
}

TcpError::Code translateNativeErrorCode(int nativeCode, TcpError::Operation operation)
{
    using Code = TcpError::Code;
    using Op   = TcpError::Operation;

    switch (operation) {
        case Op::STARTUP:
            return Code::STARTUP_FAILED;

        case Op::RESOLVE:
            switch (nativeCode) {
                case EAI_MEMORY:
                    return Code::OUT_OF_RESOURCES;
                case EAI_FAMILY:
                case EAI_SERVICE:
                case EAI_SOCKTYPE:
                    return Code::PROTOCOL_ERROR;
                default:
                    return Code::RESOLVE_FAILED;
            }

        case Op::SOCKET:
            switch (nativeCode) {
                case EMFILE:
                case ENFILE:
                case ENOBUFS:
                case ENOMEM:
                    return Code::OUT_OF_RESOURCES;
                case EAFNOSUPPORT:
                case EPROTONOSUPPORT:
                case EPROTOTYPE:
                    return Code::PROTOCOL_ERROR;
                case EINVAL:
                    return Code::INVALID_ARGUMENT;
                case EACCES:
                    return Code::PERMISSION_DENIED;
                default:
                    return Code::SOCKET_CREATION_FAILED;
            }

        case Op::CONNECT:
            switch (nativeCode) {
                case ETIMEDOUT:
                    return Code::TIMED_OUT;
                case ECONNREFUSED:
                    return Code::CONNECTION_REFUSED;
                case EHOSTUNREACH:
                case ENETUNREACH:
                    return Code::HOST_UNREACHABLE;
                case ENETDOWN:
                    return Code::NETWORK_DOWN;
                case EADDRNOTAVAIL:
                    return Code::ADDRESS_NOT_AVAILABLE;
                case EINPROGRESS:
                case EALREADY:
                    return Code::WOULD_BLOCK;
                default:
                    return Code::CONNECTION_FAILED;
            }

        case Op::BIND:
            switch (nativeCode) {
                case EADDRINUSE:
                    return Code::ADDRESS_IN_USE;
                case EACCES:
                    return Code::PERMISSION_DENIED;
                case EADDRNOTAVAIL:
                    return Code::ADDRESS_NOT_AVAILABLE;
                case ENETDOWN:
                    return Code::NETWORK_DOWN;
                default:
                    return Code::CONNECTION_FAILED;
            }

        case Op::LISTEN:
            switch (nativeCode) {
                case EOPNOTSUPP:
                    return Code::PROTOCOL_ERROR;
                case EINVAL:
                    return Code::INVALID_ARGUMENT;
                default:
                    return Code::LISTEN_FAILED;
            }

        case Op::ACCEPT:
            switch (nativeCode) {
                case EAGAIN: // EWOULDBLOCK may be same value on POSIX
                    return Code::WOULD_BLOCK;
                case EMFILE:
                case ENFILE:
                case ENOBUFS:
                case ENOMEM:
                    return Code::OUT_OF_RESOURCES;
                default:
                    return Code::CONNECTION_FAILED;
            }

        case Op::SEND:
            switch (nativeCode) {
                case EPIPE:
                case ECONNRESET:
                    return Code::CONNECTION_RESET;
                case ETIMEDOUT:
                    return Code::TIMED_OUT;
                case EAGAIN: // EWOULDBLOCK may be same value on POSIX
                    return Code::WOULD_BLOCK;
                default:
                    return Code::SEND_FAILED;
            }

        case Op::RECV:
            switch (nativeCode) {
                case ECONNRESET:
                    return Code::CONNECTION_RESET;
                case ETIMEDOUT:
                    return Code::TIMED_OUT;
                case EAGAIN: // EWOULDBLOCK may be same value on POSIX
                    return Code::WOULD_BLOCK;
                default:
                    return Code::RECEIVE_FAILED;
            }

        default:
            return Code::UNKNOWN_ERROR;
    }
}

}