#pragma once

#include <cstdint>
#include <memory>

#include "tcpkit/TcpError.h"

namespace tcpkit::Backend {

struct SocketHandle;

void destroySocketHandle(SocketHandle* handle) noexcept;
struct SocketDeleter {
  void operator()(SocketHandle* h) const noexcept { destroySocketHandle(h); }
};

using SocketPtr = std::unique_ptr<SocketHandle, SocketDeleter>;

// Idempotent, process-wide initialization. Returns true on success.
// Must be called before any socket operations (connect/listen/accept).
bool startup(TcpError* outError = nullptr);
// Idempotent, process-wide cleanup. Decrements internal refcount.
void cleanup();
// Returns true if startup() has been called and not fully cleaned up.
bool isInitialized();

// Close socket if valid; safe to call multiple times. Marks handle invalid.
// Does best effort shutdown on socket.
void closeSocket(SocketHandle& handle) noexcept;

// Sends up to `length` bytes on the socket.
// Returns number of bytes sent, or -1 on error.
// May send fewer bytes than requested; callers must loop if needed.
// Blocking behavior depends on socket mode (typically blocks).
int sendSome(SocketHandle& handle, const char* data, int length, TcpError* outError = nullptr);
// Sends up to `length` bytes on the socket, waiting up to `timeoutMs`.
// Returns number of bytes sent, or -1 on error or timeout.
// If `timeoutMs` >= 0, waits for socket to become writable before sending.
// May send fewer bytes than requested; callers must loop if needed.
int sendSome(SocketHandle& handle, const char* data, int length, int timeoutMs, TcpError* outError = nullptr);
// Receives up to `length` bytes from the socket.
// Returns bytes received, 0 if the peer closed the connection, or -1 on error.
// May receive fewer bytes than requested; callers must loop if needed.
// Blocking behavior depends on socket mode (typically blocks).
int recvSome(SocketHandle& handle, char* buffer, int length, TcpError* outError = nullptr);
// Receives up to `length` bytes from the socket, waiting up to `timeoutMs`.
// Returns bytes received, 0 if the peer closed the connection, or -1 on error/timeout.
// If `timeoutMs` >= 0, waits for the socket to become readable before receiving.
// May receive fewer bytes than requested; callers must loop if needed.
int recvSome(SocketHandle& handle, char* buffer, int length, int timeoutMs, TcpError* outError = nullptr);

// Byte-order conversion helpers (host <-> network / big-endian).
// Thin wrappers over htons/ntohs/htonl/ntohl for portability and clarity.
uint16_t host2Net16(uint16_t host16);
uint16_t net2Host16(uint16_t net16);
uint32_t host2Net32(uint32_t host32);
uint32_t net2Host32(uint32_t net32);

// Sets OS-level socket send/recv timeouts (SO_SNDTIMEO / SO_RCVTIMEO).
// Passing <= 0 is treated as infinite timeout.
// Returns true on success, false on failure (sets outError if provided).
bool setRecvTimeout(SocketHandle& handle, int recvMs, TcpError* error = nullptr);
bool setSendTimeout(SocketHandle& handle, int sendMs, TcpError* error = nullptr);

// --- Server ---
//
// Creates a TCP listening socket bound to `port` (e.g. "40000").
// Returns a valid SocketPtr on success, or empty on failure (sets outError if provided).
SocketPtr listen(const char* port, TcpError* outError = nullptr);
// Waits for an incoming connection on `listener`.
// timeoutMs < 0 means wait indefinitely; otherwise waits up to timeoutMs.
// Returns a connected client SocketPtr on success.
// Returns empty on timeout or failure (sets outError if provided).
SocketPtr accept(const SocketPtr& listener, int timeoutMs, TcpError* outError = nullptr);

// --- Client ---
//
// Creates a non-blocking socket and starts connect() to `address:port`.
// Returns a SocketPtr on success. If the connect is in progress (non-blocking),
// returns a SocketPtr whose socket must be completed with connectWait/connectFinish.
// Returns empty on immediate failure (sets outError if provided).
SocketPtr connectBegin(const char* address, const char* port, TcpError* outError = nullptr);
// Waits for the non-blocking connect on `handle` to become writable (or error).
// timeoutMs < 0 means wait indefinitely; otherwise wait up to timeoutMs.
// Returns TcpError::Code::NONE on readiness, TIMED_OUT on timeout, or another error code.
TcpError::Code connectWait(SocketHandle& handle, int timeoutMs, TcpError* outError = nullptr);
// Completes a connect started by connectBegin() after connectWait() indicated readiness.
// Checks socket SO_ERROR; on success restores blocking mode and returns true.
// On failure sets outError (if provided) and returns false.
bool connectFinish(SocketHandle& handle, TcpError* outError = nullptr);

// --- Error handling ---
//
// Takes in the error code native to OS implemenation and the current TCP operation.
// Uses arguments to determine and return the correct TcpError::Code. 
TcpError::Code translateNativeErrorCode(int nativeCode, TcpError::Operation operation);

} // namespace tcpkit::Backend
