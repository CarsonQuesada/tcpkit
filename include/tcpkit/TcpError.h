#pragma once

#include <string>

namespace tcpkit {

class TcpError {
public:
    enum class Code {
        NONE = 0,
        CONNECTION_FAILED,
        SEND_FAILED,
        RECEIVE_FAILED,
        TIMED_OUT,
        ADDRESS_IN_USE,
        CONNECTION_RESET,
        CONNECTION_REFUSED,
        CONNECTION_CLOSED,
        HOST_UNREACHABLE,
        INVALID_HANDLE,
        INVALID_ARGUMENT,
        RESOLVE_FAILED,
        PROTOCOL_ERROR,
        BUFFER_TOO_SMALL,
        STARTUP_FAILED,
        NOT_INITIALIZED,
        NETWORK_DOWN,
        SOCKET_CREATION_FAILED,
        PERMISSION_DENIED,
        ADDRESS_NOT_AVAILABLE,
        OUT_OF_RESOURCES,
        WOULD_BLOCK,
        LISTEN_FAILED,
        SOCKET_OPTION_FAILED,
        CANCELLED,
        INVALID_HEADER,
        UNKNOWN_ERROR
    };

    enum class Operation {
        NONE = 0,
        STARTUP,
        RESOLVE,
        SOCKET,
        SETSOCKOPT,
        CONNECT,
        BIND,
        LISTEN,
        ACCEPT,
        SEND,
        RECV
    };

    inline void set(Code c, Operation op, int nativeCode = 0) {
        code_ = c;
        operation_ = op;
        nativeErrorCode_ = nativeCode;

        requestedBytes_   = 0;
        transferredBytes_ = 0;
    }
    inline void setTransportStatus(int requestedBytes, int transferredBytes) {
        nativeErrorCode_ = requestedBytes;
        transferredBytes_ = transferredBytes;
    }
    inline void clear() {
        code_ = Code::NONE;
        operation_ = Operation::NONE;
        nativeErrorCode_ = 0;

        requestedBytes_   = 0;
        transferredBytes_ = 0;
    }

    inline Code code() const { return code_; }

    std::string getMsg() const;
    static int rankErrorCode(TcpError::Code code);
    inline static TcpError::Code getPriorityCode(TcpError::Code a, TcpError::Code b) {
        return rankErrorCode(a) > rankErrorCode(b) ? a : b;
    }

private:
    Code code_ = Code::NONE;
    Operation operation_ = Operation::NONE;
    int nativeErrorCode_ = 0;
    int requestedBytes_ = 0;
    int transferredBytes_ = 0;
};

} // namespace tcpkit