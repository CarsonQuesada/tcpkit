#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <atomic>
#include <mutex>

#include "tcpkit/detail/Backend.h"

namespace tcpkit::Backend {

namespace {
    std::mutex g_wsaInitMutex;
    std::atomic<int> g_wsaRefCount{0};

    static bool enableReuseAddr(SOCKET s, TcpError* outError) {
        const BOOL opt = TRUE;
        if (::setsockopt(s, SOL_SOCKET, SO_REUSEADDR,
                        reinterpret_cast<const char*>(&opt),
                        sizeof(opt)) == SOCKET_ERROR) {
            if (outError) {
            outError->set(TcpError::Code::SOCKET_OPTION_FAILED,
                            TcpError::Operation::SETSOCKOPT,
                            ::WSAGetLastError());
            }
            return false;
        }
        return true;
    }

    static bool setNonBlocking(SOCKET sock, bool nonBlocking)
    {
        u_long mode = nonBlocking ? 1UL : 0UL;
        return ::ioctlsocket(sock, FIONBIO, &mode) == 0;
    }

    static void freeAddrinfo(addrinfo* p) noexcept
    {
        if (p) ::freeaddrinfo(p);
    }
}

struct SocketHandle {
    SOCKET sock = INVALID_SOCKET;
};

void destroySocketHandle(SocketHandle* handle) noexcept
{
    if (!handle) return;
    closeSocket(*handle);
    delete handle;
}

bool startup(TcpError* outError) {
  std::lock_guard<std::mutex> lock(g_wsaInitMutex);

  if (g_wsaRefCount.load(std::memory_order_relaxed) > 0) {
    g_wsaRefCount.fetch_add(1, std::memory_order_relaxed);
    if (outError) outError->set(TcpError::Code::NONE, TcpError::Operation::STARTUP, 0);
    return true;
  }

  WSADATA wsa{};
  int rc = ::WSAStartup(MAKEWORD(2, 2), &wsa);
  if (rc != 0) {
    if (outError) outError->set(TcpError::Code::STARTUP_FAILED, TcpError::Operation::STARTUP, rc);
    return false;
  }

  g_wsaRefCount.store(1, std::memory_order_relaxed);
  if (outError) outError->set(TcpError::Code::NONE, TcpError::Operation::STARTUP, 0);
  return true;
}

void cleanup() {
  std::lock_guard<std::mutex> lock(g_wsaInitMutex);

  int currentCount = g_wsaRefCount.load(std::memory_order_relaxed);
  if (currentCount <= 0) 
    return;

  currentCount = g_wsaRefCount.fetch_sub(1, std::memory_order_relaxed) - 1;
  if (currentCount == 0) {
    ::WSACleanup();
  }
}

bool isInitialized()
{
    return g_wsaRefCount.load(std::memory_order_relaxed) > 0;
}

void closeSocket(SocketHandle& handle) noexcept
{
    if (handle.sock != INVALID_SOCKET) {
        ::shutdown(handle.sock, SD_BOTH); // best effort; may fail for listener/unconnected 
        ::closesocket(handle.sock);
        handle.sock = INVALID_SOCKET;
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

    int bytesSent = ::send(handle.sock, data, length, 0);
    if (bytesSent == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::SEND);
            outError->set(code, TcpError::Operation::SEND, wsa);
        }
        return -1;
    }

    return bytesSent;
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

    int result = ::select(0, nullptr, &writeSet, nullptr, ptv);
    if (result == 0) {
        if (outError) {
            outError->set(TcpError::Code::TIMED_OUT, TcpError::Operation::SEND, 0);
        }
        return -1;
    } else if (result == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::SEND);
            outError->set(code, TcpError::Operation::SEND, wsa);
        }
        return -1;
    }

    int bytesSent = ::send(handle.sock, data, length, 0);
    if (bytesSent == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::SEND);
            outError->set(code, TcpError::Operation::SEND, wsa);
        }
        return -1;
    }

    return bytesSent;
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

    int bytesReceived = ::recv(handle.sock, buffer, length, 0);
    if (bytesReceived == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::RECV);
            outError->set(code, TcpError::Operation::RECV, wsa);
        }
        return -1;
    }
    if (bytesReceived == 0) {
        if (outError)
            outError->set(TcpError::Code::CONNECTION_CLOSED, TcpError::Operation::RECV, 0);
        return 0;
    }

    return bytesReceived;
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

    int result = ::select(0, &readSet, nullptr, nullptr, ptv);
    if (result == 0) {
        if (outError) {
            outError->set(TcpError::Code::TIMED_OUT, TcpError::Operation::RECV, 0);
        }
        return -1;
    } else if (result == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::RECV);
            outError->set(code, TcpError::Operation::RECV, wsa);
        }
        return -1;
    }

    int bytesReceived = ::recv(handle.sock, buffer, length, 0);
    if (bytesReceived == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::RECV);
            outError->set(code, TcpError::Operation::RECV, wsa);
        }
        return -1;
    }
    if (bytesReceived == 0) {
        if (outError)
            outError->set(TcpError::Code::CONNECTION_CLOSED, TcpError::Operation::RECV, 0);
        return 0;
    }

    return bytesReceived;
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

    int result = 0;
    int timeoutMs = (recvMs <= 0) ? 0 : recvMs;
    result = setsockopt(handle.sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
    if (result == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::SETSOCKOPT);
            outError->set(code, TcpError::Operation::SETSOCKOPT, wsa);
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

    int result = 0;
    int timeoutMs = (sendMs <= 0) ? 0 : sendMs;
    result = setsockopt(handle.sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
    if (result == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::SETSOCKOPT);
            outError->set(code, TcpError::Operation::SETSOCKOPT, wsa);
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

    SOCKET listenerSock = INVALID_SOCKET;
    TcpError::Operation lastOp = TcpError::Operation::NONE;
    int lastNative = 0;
    TcpError::Code bestCode = TcpError::Code::NONE;

    for (addrinfo* ai = list; ai; ai = ai->ai_next) {
        listenerSock = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (listenerSock == INVALID_SOCKET) {
            lastOp = TcpError::Operation::SOCKET;
            lastNative = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            continue;
        }

        if (!enableReuseAddr(listenerSock, outError)) {
            ::closesocket(listenerSock);
            return {};
        }

        if (::bind(listenerSock, ai->ai_addr, (int)ai->ai_addrlen) == SOCKET_ERROR) {
            lastOp = TcpError::Operation::BIND;
            lastNative = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            ::closesocket(listenerSock);
            listenerSock = INVALID_SOCKET;
            continue;
        }

        if (::listen(listenerSock, SOMAXCONN) == SOCKET_ERROR) {
            lastOp = TcpError::Operation::LISTEN;
            lastNative = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            ::closesocket(listenerSock);
            listenerSock = INVALID_SOCKET;
            continue;
        }

        // success
        break;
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

    int result = ::select(0, &readSet, nullptr, nullptr, ptv);
    if (result == 0) {
        if (outError) {
            outError->set(TcpError::Code::TIMED_OUT, TcpError::Operation::ACCEPT, 0);
        }
        return {};
    } else if (result == SOCKET_ERROR) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::ACCEPT);
            outError->set(code, TcpError::Operation::ACCEPT, wsa);
        }
        return {};
    }

    SOCKET clientSock = ::accept(listener->sock, nullptr, nullptr);
    if (clientSock == INVALID_SOCKET) {
        if (outError) {
            int wsa = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::ACCEPT);
            outError->set(code, TcpError::Operation::ACCEPT, wsa);
        }
        return {};
    }

    SocketPtr client(new SocketHandle());
    client->sock = clientSock;
    if (outError)
        outError->set(TcpError::Code::NONE, TcpError::Operation::ACCEPT, 0);
    return client;
}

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

    SOCKET sock = INVALID_SOCKET;
    int lastNative = 0;
    TcpError::Operation lastOp = TcpError::Operation::NONE;
    TcpError::Code bestCode = TcpError::Code::NONE;

    for (addrinfo* ai = list; ai; ai = ai->ai_next) {
        sock = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock == INVALID_SOCKET) {
            lastOp = TcpError::Operation::SOCKET;
            lastNative = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            continue;
        }

        if (!setNonBlocking(sock, true)) {
            lastOp = TcpError::Operation::SETSOCKOPT;
            lastNative = WSAGetLastError();
            TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
            bestCode = TcpError::getPriorityCode(bestCode, code);
            ::closesocket(sock);
            sock = INVALID_SOCKET;
            continue;
        }

        int result = ::connect(sock, ai->ai_addr, (int)ai->ai_addrlen);
        if (result == 0) {
            SocketPtr socketPtr(new SocketHandle());
            socketPtr->sock = sock;

            if (outError)
                outError->set(TcpError::Code::NONE, TcpError::Operation::CONNECT, 0);

            freeAddrinfo(list);
            return socketPtr;
        }

        int wsa = WSAGetLastError();
        if (wsa == WSAEWOULDBLOCK || wsa == WSAEINPROGRESS || wsa == WSAEALREADY) {
            // in progress
            SocketPtr socketPtr(new SocketHandle());
            socketPtr->sock = sock;
            freeAddrinfo(list);
            return socketPtr;
        }

        // immediate failure
        lastOp = TcpError::Operation::CONNECT;
        lastNative = wsa;
        TcpError::Code code = translateNativeErrorCode(lastNative, lastOp);
        bestCode = TcpError::getPriorityCode(bestCode, code);

        ::closesocket(sock);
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
        if (outError)
            outError->set(TcpError::Code::INVALID_HANDLE, TcpError::Operation::CONNECT, 0);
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

    int result = ::select(0, nullptr, &writeSet, &exceptSet, ptv);
    if (result == 0) {
        if (outError)
            outError->set(TcpError::Code::TIMED_OUT, TcpError::Operation::CONNECT, 0);
        return TcpError::Code::TIMED_OUT;
    }
    if (result == SOCKET_ERROR) {
        int wsa = WSAGetLastError();
        TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::CONNECT);
        if (outError)
            outError->set(code, TcpError::Operation::CONNECT, wsa);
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
    int optlen = sizeof(soerr);
    int result = ::getsockopt(handle.sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soerr), &optlen);

    if (result == SOCKET_ERROR) {
        int wsa = WSAGetLastError();
        TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::CONNECT);
        if (outError)
            outError->set(code, TcpError::Operation::CONNECT, wsa);
        return false;
    }
    if (soerr != 0) {
        TcpError::Code code = translateNativeErrorCode(soerr, TcpError::Operation::CONNECT);
        if (outError)
            outError->set(code, TcpError::Operation::CONNECT, soerr);
        return false;
    }

    if (!setNonBlocking(handle.sock, false)) {
        int wsa = WSAGetLastError();
        TcpError::Code code = translateNativeErrorCode(wsa, TcpError::Operation::CONNECT);
        if (outError)
            outError->set(code, TcpError::Operation::CONNECT, wsa);
        return false;
    }

    return true;
}

TcpError::Code translateNativeErrorCode(int nativeCode, TcpError::Operation operation)
{
    using Code = TcpError::Code;
    using Op   = TcpError::Operation;

    switch (operation) {
        case Op::STARTUP:
            switch (nativeCode) {
                case WSASYSNOTREADY:
                case WSAVERNOTSUPPORTED:
                case WSAEINPROGRESS:
                    return Code::STARTUP_FAILED;
                default:
                    return Code::STARTUP_FAILED;
            }

        case Op::RESOLVE:
            switch (nativeCode) {
                case WSANOTINITIALISED:
                    return Code::NOT_INITIALIZED;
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
                case WSANOTINITIALISED:
                    return Code::NOT_INITIALIZED;
                case WSAENOBUFS:
                case WSAEMFILE:
                    return Code::OUT_OF_RESOURCES;
                case WSAEAFNOSUPPORT:
                case WSAEPROTONOSUPPORT:
                case WSAEPROTOTYPE:
                    return Code::PROTOCOL_ERROR;
                case WSAEINVAL:
                    return Code::INVALID_ARGUMENT;
                default:
                    return Code::SOCKET_CREATION_FAILED;
            }

        case Op::CONNECT:
            switch (nativeCode) {
                case WSANOTINITIALISED:
                    return Code::NOT_INITIALIZED;
                case WSAEADDRNOTAVAIL:
                    return Code::ADDRESS_NOT_AVAILABLE;
                case WSAETIMEDOUT:
                    return Code::TIMED_OUT;
                case WSAECONNREFUSED:
                    return Code::CONNECTION_REFUSED;
                case WSAENETUNREACH:
                case WSAEHOSTUNREACH:
                    return Code::HOST_UNREACHABLE;
                case WSAENETDOWN:
                    return Code::NETWORK_DOWN;
                default:
                    return Code::CONNECTION_FAILED;
            }

        case Op::BIND:
            switch (nativeCode) {
                case WSANOTINITIALISED:
                    return Code::NOT_INITIALIZED;
                case WSAEADDRINUSE:
                    return Code::ADDRESS_IN_USE;
                case WSAEACCES:
                    return Code::PERMISSION_DENIED;
                case WSAEADDRNOTAVAIL:
                    return Code::ADDRESS_NOT_AVAILABLE;
                case WSAENETDOWN:
                    return Code::NETWORK_DOWN;
                default:
                    return Code::CONNECTION_FAILED;
            }

        case Op::LISTEN:
            switch (nativeCode) {
                case WSANOTINITIALISED:
                    return Code::NOT_INITIALIZED;
                case WSAEOPNOTSUPP:
                    return Code::PROTOCOL_ERROR;
                case WSAEINVAL:
                    return Code::INVALID_ARGUMENT;
                default:
                    return Code::LISTEN_FAILED;
            }

        case Op::ACCEPT:
            switch (nativeCode) {
                case WSANOTINITIALISED:
                    return Code::NOT_INITIALIZED;
                case WSAEWOULDBLOCK:
                    return Code::WOULD_BLOCK;
                case WSAENOBUFS:
                case WSAEMFILE:
                    return Code::OUT_OF_RESOURCES;
                default:
                    return Code::CONNECTION_FAILED;
            }

        case Op::SEND:
            switch (nativeCode) {
                case WSANOTINITIALISED:
                    return Code::NOT_INITIALIZED;
                case WSAECONNRESET:
                case WSAECONNABORTED:
                    return Code::CONNECTION_RESET;
                case WSAETIMEDOUT:
                    return Code::TIMED_OUT;
                case WSAEWOULDBLOCK:
                    return Code::WOULD_BLOCK;
                default:
                    return Code::SEND_FAILED;
            }

        case Op::RECV:
            switch (nativeCode) {
                case WSANOTINITIALISED:
                    return Code::NOT_INITIALIZED;
                case WSAECONNRESET:
                case WSAECONNABORTED:
                    return Code::CONNECTION_RESET;
                case WSAETIMEDOUT:
                    return Code::TIMED_OUT;
                case WSAEWOULDBLOCK:
                    return Code::WOULD_BLOCK;
                default:
                    return Code::RECEIVE_FAILED;
            }

        default:
            return Code::UNKNOWN_ERROR;
    }
}

} // namespace tcpkit::Backend
