# tcpkit

A cross-platform TCP transport library focused on explicit timeout, cancellation,
and error semantics.

## About

`tcpkit` is a thin abstraction over TCP socket APIs designed to make real-world
TCP behavior explicit and predictable across platforms.

The library provides a blocking socket API with optional timeouts and
cancellation, along with detailed error reporting. It is intended as a low-level
building block rather than a full networking framework.

---

## Scope

`tcpkit` focuses on providing a correct and predictable TCP transport layer.
Higher-level protocols and session management are intentionally out of scope.

---

### Features

- Blocking TCP socket API
- Explicit timeout handling
- Cooperative cancellation support
- Detailed error and status reporting
- IPv4 support
- Windows and Linux / WSL support

---

## Usage

### Creating a TCP Context

Before creating sockets, a `TcpContext` must be created to initialize the backend.

```cpp
tcpkit::TcpError error;
auto contextOpt = tcpkit::TcpContext::create(&error);
if (!contextOpt.has_value()) {
    printf("%s\n", error.getMsg());
}
```

The backend is initialized when the context is created and cleaned up automatically
when the context is destroyed. Creating multiple contexts is safe; an internal
reference count is maintained.

---

### Creating a Server Socket

```cpp
const char* port = "40000";

tcpkit::TcpListener listener;
if (!listener.listen(port)) {
    printf("%s\n", listener.lastErrorMessage());
    return 1;
}

auto serverSockOpt = listener.accept();
if (!serverSockOpt.has_value()) {
    printf("%s\n", listener.lastErrorMessage());
    return 1;
}

tcpkit::TcpSocket& serverSock = serverSockOpt.value();
```

---

### Creating a Client Socket

```cpp
const char* address = "127.0.0.1";
const char* port = "40000";

tcpkit::TcpError error;
auto clientOpt = tcpkit::TcpClient::connect(address, port, &error);
if (!clientOpt.has_value()) {
    printf("%s\n", error.getMsg());
    return 1;
}

tcpkit::TcpSocket& client = clientOpt.value();
```

---

### Sending and Receiving Messages

```cpp
std::string message = "Hello, TCP";

auto status = sock.sendMessage(message.data(), message.size());
// handle status ...

char buffer[1024];
int msgLen = 0;

status = sock.recvMessage(buffer, sizeof(buffer), msgLen);
// handle status ...
```

Socket operations return a `TcpSocket::Status` value:
```cpp
switch (status) {
    case tcpkit::TcpSocket::Status::OK:
        break;
    case tcpkit::TcpSocket::Status::CLOSED:
    case tcpkit::TcpSocket::Status::TIMED_OUT:
    case tcpkit::TcpSocket::Status::CANCELLED:
    case tcpkit::TcpSocket::Status::ERROR:
        printf("%s\n", sock.lastErrorMessage());
        return 1;
}
```

---

### Timeouts

Timeouts can be configured per socket:

```cpp
sock.setRecvTimeout(5000); // 5 seconds
sock.setSendTimeout(5000);
```

Timeout values:
* `timeoutMs > 0`: finite timeout in milliseconds
* `timeoutMs <= 0`: infinite (blocking) behavior

---

### Cancellation

Some APIs support cancellation via TcpCancelToken:

```cpp
tcpkit::TcpCancelToken cancel;

listener.accept(&cancel);

// From another thread:
cancel.cancel();
```

Cancellation is cooperative and does not rely on signals or thread interruption.

---

## Design Notes
* `tcpkit` is intentionally a **blocking** API.
* High-level socket code enforces timeout and cancellation semantics.
* On POSIX systems, `SIGPIPE` is suppressed to prevent process termination.
* When timeout if finite a `WOULD_BLOCK` error code may be treated as `TIMED_OUT`.
* Cancellation always takes precedence over timeouts.
* IPv6 support is intentionally avoided because of platform-specific edge cases.

---

## Building and Testing

This project uses CMake presets to build tests and demos.  
All built executables are placed in the `out/` directory.

---

### Building the Tests

From the project root directory:

**Windows**
```bash
cmake --preset win-tests
cmake --build --preset win-debug-tests
```

**Linux**
```bash
cmake --preset linux-debug-tests
cmake --build --preset linux-debug-tests
```

The test executable is named:
* `TcpTests`

---

### Building the Demos

From the project root directory:

**Windows**
```bash
cmake --preset win-demos
cmake --build --preset win-debug-demos
```

**Linux**
```bash
cmake --preset linux-debug-demos
cmake --build --preset linux-debug-demos
```

The demo executables are named:
* `EchoServer`
* `EchoClient`
