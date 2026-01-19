#include <iostream>
#include <optional>
#include <string>
#include <csignal>

#include "tcpkit/TcpContext.h"
#include "tcpkit/TcpSocket.h"
#include "tcpkit/TcpCancelToken.h"

static volatile std::sig_atomic_t g_sigint = 0;
static tcpkit::TcpCancelToken g_tcpCancel;

void signal_handler(int signal_num) {
    if (signal_num == SIGINT) {
        g_sigint = 1;
    }
}

static void requestShutdown() {
    g_tcpCancel.cancel();
}

int main(int argc, char* argv[]) {
    std::signal(SIGINT, signal_handler);

    constexpr int argCount = 2;
    if (argc != (argCount + 1)) {
        std::cout << "incorrect argument count passed for execution. Argument count should be: "
                  << argCount << std::endl;
        return 1;
    }

    const std::string address = argv[1];
    const std::string port = argv[2];

    tcpkit::TcpError tcpError;
    std::optional<tcpkit::TcpContext> tcpContextOpt = tcpkit::TcpContext::create(&tcpError);
    if (!tcpContextOpt.has_value()) {
        std::cout << tcpError.getMsg() << std::endl;
        return 1;
    }

    std::cout << "Starting client side demo. . .\n";

    const int timeoutMs = 5000;
    std::optional<tcpkit::TcpSocket> clientOpt = tcpkit::TcpSocket::connect(address, port, timeoutMs, &tcpError);

    if (!clientOpt.has_value()) {
        std::cout << tcpError.getMsg() << std::endl;
        return 1;
    }

    tcpkit::TcpSocket& client = clientOpt.value();

    // User input
    constexpr int charLimit = 20;
    std::string userMsg;
    std::cout << "Enter message to server (limit: " << charLimit
              << " characters). Message will be echoed back.\nMessage: ";

    std::getline(std::cin >> std::ws, userMsg);

    if (userMsg.empty()) {
        std::cout << "No message entered.\n";
        return 0;
    }
    if (userMsg.size() > static_cast<std::size_t>(charLimit)) {
        std::cout << "Exceeded character limit\n";
        return 0;
    }

    // If Ctrl+C happened during input
    if (g_sigint) {
        requestShutdown();
        std::cout << "\nCancelled.\n";
        return 0;
    }

    client.setRecvTimeout(timeoutMs);
    client.setSendTimeout(timeoutMs);

    // Send
    std::cout << "Sending message: " << userMsg << "\n";
    tcpkit::TcpSocket::Status status = client.sendMessage(userMsg.data(), userMsg.size(), &g_tcpCancel);
    switch (status) {
        case tcpkit::TcpSocket::Status::OK:
            // message sent successfully
            break;
        case tcpkit::TcpSocket::Status::TIMED_OUT:
            std::cout << "Send timed out.\n";
            return 0;
        case tcpkit::TcpSocket::Status::CLOSED:
            std::cout << "Connection closed while sending.\n";
            return 0;
        case tcpkit::TcpSocket::Status::CANCELLED:
            std::cout << "Send cancelled (shutdown).\n";
            return 0;
        case tcpkit::TcpSocket::Status::ERROR:
        default:
            std::cout << client.lastErrorMessage() << std::endl;
            return 1;
    }

    if (g_sigint) requestShutdown();

    if (status != tcpkit::TcpSocket::Status::OK) {
        std::cout << client.lastErrorMessage() << "\n";
        return (status == tcpkit::TcpSocket::Status::ERROR) ? 1 : 0;
    }

    std::cout << "Sent message successfully. Waiting for echo...\n";

    // Receive echo
    char buffer[charLimit + 1] = {};
    int msgLen = 0;

    status = client.recvMessage(buffer, charLimit, msgLen, &g_tcpCancel);
    switch (status) {
        case tcpkit::TcpSocket::Status::OK:
            break;
        case tcpkit::TcpSocket::Status::CANCELLED:
            std::cout << "Recieved cancelled" << std::endl;
            return 0;
        case tcpkit::TcpSocket::Status::TIMED_OUT:
        case tcpkit::TcpSocket::Status::CLOSED:
            std::cout << client.lastErrorMessage() << std::endl;
            return 0;
        case tcpkit::TcpSocket::Status::ERROR:
        default:
            std::cout << client.lastErrorMessage() << std::endl;
            return 1;
    }

    if (msgLen < 0) msgLen = 0;
    if (msgLen > charLimit) msgLen = charLimit;
    buffer[msgLen] = '\0';

    std::string recvdMsg(buffer, static_cast<std::size_t>(msgLen));
    std::cout << "Received echo (" << msgLen << " bytes): " << recvdMsg << "\n";

    std::cout << "Closing socket...\n";
    client.close();
    std::cout << "Socket closed.\n";

    return 0;
}
