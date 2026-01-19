#include "tcpkit/TcpError.h"

namespace tcpkit {

thread_local TcpError g_lastError{};

// void setLastError(TcpError::Code code, TcpError::Operation operation, int nativeErrorCode)
// {
//     g_lastError.code = code;
//     g_lastError.operation = operation;
//     g_lastError.nativeErrorCode = nativeErrorCode;

//     g_lastError.address.clear();
//     g_lastError.port.clear();
//     g_lastError.requestedBytes = 0;
//     g_lastError.transferredBytes = 0;
// }

// TcpError getLastError()
// {
//     return g_lastError;
// }

std::string TcpError::getMsg() const
{
    const char* codeMsg = nullptr;
    const char* opMsg = nullptr;

    // Code message
    switch (code_) {
        case TcpError::Code::NONE:                  codeMsg = "No error."; break;

        case TcpError::Code::CONNECTION_FAILED:     codeMsg = "Connection failed."; break;
        case TcpError::Code::SEND_FAILED:           codeMsg = "Send failed."; break;
        case TcpError::Code::RECEIVE_FAILED:        codeMsg = "Receive failed."; break;
        case TcpError::Code::TIMED_OUT:             codeMsg = "Timed out."; break;

        case TcpError::Code::ADDRESS_IN_USE:        codeMsg = "Address already in use."; break;
        case TcpError::Code::CONNECTION_RESET:      codeMsg = "Connection reset by peer."; break;
        case TcpError::Code::CONNECTION_REFUSED:    codeMsg = "Connection refused by server."; break;
        case TcpError::Code::CONNECTION_CLOSED:     codeMsg = "Connection closed."; break;
        case TcpError::Code::HOST_UNREACHABLE:      codeMsg = "Host unreachable."; break;

        case TcpError::Code::INVALID_HANDLE:        codeMsg = "Invalid socket handle."; break;
        case TcpError::Code::INVALID_ARGUMENT:      codeMsg = "Invalid argument."; break;

        case TcpError::Code::RESOLVE_FAILED:        codeMsg = "Address resolution failed."; break;
        case TcpError::Code::PROTOCOL_ERROR:        codeMsg = "Protocol error."; break;
        case TcpError::Code::BUFFER_TOO_SMALL:      codeMsg = "Buffer too small."; break;

        case TcpError::Code::STARTUP_FAILED:        codeMsg = "Network startup failed."; break;

        case TcpError::Code::NOT_INITIALIZED:       codeMsg = "Networking not initialized (did you forget to call startup?)."; break;

        case TcpError::Code::NETWORK_DOWN:          codeMsg = "Network is down."; break;
        case TcpError::Code::SOCKET_CREATION_FAILED:codeMsg = "Socket creation failed."; break;
        case TcpError::Code::PERMISSION_DENIED:     codeMsg = "Permission denied."; break;
        case TcpError::Code::ADDRESS_NOT_AVAILABLE: codeMsg = "Address not available."; break;
        case TcpError::Code::OUT_OF_RESOURCES:      codeMsg = "Out of system resources."; break;
        case TcpError::Code::WOULD_BLOCK:           codeMsg = "Operation would block."; break;
        case TcpError::Code::LISTEN_FAILED:         codeMsg = "Listen Failed"; break;
        case TcpError::Code::SOCKET_OPTION_FAILED:  codeMsg = "Setting socket option failed"; break;
        case TcpError::Code::CANCELLED:             codeMsg = "Cancelled called"; break; 
        case TcpError::Code::INVALID_HEADER:        codeMsg = "Invalid header"; break;  

        case TcpError::Code::UNKNOWN_ERROR:         codeMsg = "Unknown error."; break;
        default:                                    codeMsg = "Unknown error."; break;
    }

    // Operation message
    switch (operation_) {
        case TcpError::Operation::NONE:    opMsg = ""; break;
        case TcpError::Operation::STARTUP: opMsg = " (during startup)"; break;
        case TcpError::Operation::RESOLVE: opMsg = " (during resolve)"; break;
        case TcpError::Operation::SOCKET:  opMsg = " (during socket creation)"; break;
        case TcpError::Operation::CONNECT: opMsg = " (during connect)"; break;
        case TcpError::Operation::BIND:    opMsg = " (during bind)"; break;
        case TcpError::Operation::LISTEN:  opMsg = " (during listen)"; break;
        case TcpError::Operation::ACCEPT:  opMsg = " (during accept)"; break;
        case TcpError::Operation::SEND:    opMsg = " (during send)"; break;
        case TcpError::Operation::RECV:    opMsg = " (during receive)"; break;
        default:                           opMsg = ""; break;
    }

    std::string msg(codeMsg);
    msg += opMsg;

    // Byte counts for send/recv.
    if (requestedBytes_ > 0) {
        msg += " [requested: " + std::to_string(requestedBytes_) + " bytes]";
    }
    if (transferredBytes_ > 0) {
        msg += " [transferred: " + std::to_string(transferredBytes_) + " bytes]";
    }

    // Native code
    if (nativeErrorCode_ != 0) {
        msg += " [Native error code: " + std::to_string(nativeErrorCode_) + "]";
    }

    return msg;
}

int TcpError::rankErrorCode(Code c)
{
    switch (c) {
        case Code::NONE:
            return 0;

        // Caller / API misuse
        case Code::INVALID_ARGUMENT:
        case Code::INVALID_HANDLE:
        case Code::BUFFER_TOO_SMALL:
            return 100;

        // Global state / initialization problems
        case Code::NOT_INITIALIZED:
        case Code::STARTUP_FAILED:
            return 95;

        // Server setup problems
        case Code::PERMISSION_DENIED:
        case Code::ADDRESS_IN_USE:
        case Code::ADDRESS_NOT_AVAILABLE:
        case Code::SOCKET_OPTION_FAILED:
        case Code::LISTEN_FAILED:
            return 90;

        // Fundamental creation / system resource failures
        case Code::SOCKET_CREATION_FAILED:
        case Code::OUT_OF_RESOURCES:
        case Code::NETWORK_DOWN:
            return 85;

        // Address resolution problems
        case Code::RESOLVE_FAILED:
            return 80;

        // Networking reachability problems
        case Code::HOST_UNREACHABLE:
            return 70;

        // Connection outcomes
        case Code::CONNECTION_REFUSED:
            return 60;

        case Code::TIMED_OUT:
            return 55;

        case Code::CONNECTION_RESET:
            return 50;

        case Code::CONNECTION_CLOSED:
            return 45;

        // Protocol-level / peer behavior issues
        case Code::PROTOCOL_ERROR:
            return 40;

        // I/O failures
        case Code::SEND_FAILED:
        case Code::RECEIVE_FAILED:
            return 35;

        // Generic fallback
        case Code::CONNECTION_FAILED:
            return 20;

        // Nonblocking
        case Code::WOULD_BLOCK:
            return 5;

        case Code::UNKNOWN_ERROR:
        default:
            return 10;
    }
}

} // namespace tcpkit
