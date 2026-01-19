#include "Tests.h"
#include "TestUtils.h"

#include <thread>
#include <atomic>
#include <string>
#include <cstring>

#include "tcpkit/TcpContext.h"
#include "tcpkit/TcpListener.h"
#include "tcpkit/TcpSocket.h"
#include "tcpkit/TcpCancelToken.h"
#include "tcpkit/TcpError.h"
#include "tcpkit/TcpHeader.h"

TEST(TcpContext_Create_Initialized) {
    tcpkit::TcpError tcpError;
    auto tcpContextOptional = tcpkit::TcpContext::create(&tcpError);

    REQUIRE_MSG(tcpContextOptional.has_value(), tcpError.getMsg());
    REQUIRE_MSG(tcpContextOptional->initialized(), tcpError.getMsg());
}

TEST(TcpListener_Listen_OnFreePort) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener tcpListener;
    REQUIRE_MSG(testutil::listenOnFreePort(tcpListener), tcpListener.lastErrorMessage());

    tcpListener.close();
}

TEST(TcpListener_AcceptTimeout_ReturnsNullopt) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener tcpListener;
    REQUIRE_MSG(testutil::listenOnFreePort(tcpListener), tcpListener.lastErrorMessage());

    auto acceptedSocketOptional = tcpListener.accept(50);
    REQUIRE_MSG(!acceptedSocketOptional.has_value(), tcpListener.lastErrorMessage());

    tcpListener.close();
}

TEST(TcpListener_AcceptCancelled_ReturnsNullopt) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener tcpListener;
    REQUIRE_MSG(testutil::listenOnFreePort(tcpListener), tcpListener.lastErrorMessage());

    tcpkit::TcpCancelToken tcpCancelToken;
    tcpCancelToken.cancel();

    auto acceptedSocketOptional = tcpListener.accept(&tcpCancelToken);
    REQUIRE_MSG(!acceptedSocketOptional.has_value(), tcpListener.lastErrorMessage());

    tcpListener.close();
}

TEST(TcpSocket_RoundTrip_SendMessage_RecvMessage) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    std::atomic_bool serverThreadReady{false};
    std::string serverReceivedMessage;
    std::string clientReceivedMessage;

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            serverThreadReady.store(true, std::memory_order_release);

            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            tcpkit::TcpSocket& serverSocket = *acceptedSocketOptional;

            char serverReceiveBuffer[256];
            int serverReceivedLength = 0;

            tcpkit::TcpSocket::Status serverReceiveStatus = serverSocket.recvMessage(serverReceiveBuffer, (int)sizeof(serverReceiveBuffer), serverReceivedLength);

            REQUIRE_MSG(serverReceiveStatus == tcpkit::TcpSocket::Status::OK, serverSocket.lastErrorMessage());

            serverReceivedMessage.assign(serverReceiveBuffer, serverReceiveBuffer + serverReceivedLength);

            const std::string serverReplyMessage = "pong";
            tcpkit::TcpSocket::Status serverSendStatus = serverSocket.sendMessage(serverReplyMessage.data(), (int)serverReplyMessage.size());

            REQUIRE_MSG(serverSendStatus == tcpkit::TcpSocket::Status::OK, serverSocket.lastErrorMessage());
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    while (!serverThreadReady.load(std::memory_order_acquire)) {
        testutil::sleepMs(1);
    }

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional = tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);

        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());
        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

        const std::string clientRequestMessage = "ping";
        tcpkit::TcpSocket::Status clientSendStatus =
            clientSocket.sendMessage(clientRequestMessage.data(), (int)clientRequestMessage.size());

        REQUIRE_MSG(clientSendStatus == tcpkit::TcpSocket::Status::OK, clientSocket.lastErrorMessage());

        char clientReceiveBuffer[256];
        int clientReceivedLength = 0;

        tcpkit::TcpSocket::Status clientReceiveStatus =
            clientSocket.recvMessage(clientReceiveBuffer, (int)sizeof(clientReceiveBuffer), clientReceivedLength);

        REQUIRE_MSG(clientReceiveStatus == tcpkit::TcpSocket::Status::OK, clientSocket.lastErrorMessage());

        clientReceivedMessage.assign(clientReceiveBuffer, clientReceiveBuffer + clientReceivedLength);
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }

    REQUIRE_EQ(serverReceivedMessage, std::string("ping"));
    REQUIRE_EQ(clientReceivedMessage, std::string("pong"));
}

TEST(TcpSocket_RecvMessage_BufferTooSmall_Fails) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            tcpkit::TcpSocket& serverSocket = *acceptedSocketOptional;

            std::string largeMessage(200, 'A');
            tcpkit::TcpSocket::Status serverSendStatus =
                serverSocket.sendMessage(largeMessage.data(), (int)largeMessage.size());

            REQUIRE_MSG(serverSendStatus == tcpkit::TcpSocket::Status::OK, serverSocket.lastErrorMessage());
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional = tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);

        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());
        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

        char tinyReceiveBuffer[16];
        int receivedLength = 0;

        tcpkit::TcpSocket::Status clientReceiveStatus = clientSocket.recvMessage(tinyReceiveBuffer, (int)sizeof(tinyReceiveBuffer), receivedLength);

        REQUIRE_MSG(clientReceiveStatus == tcpkit::TcpSocket::Status::ERROR, clientSocket.lastErrorMessage());
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }
}

TEST(TcpSocket_Close_MakesSendFail) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            testutil::sleepMs(100);
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional = tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);

        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());
        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

        clientSocket.close();

        const std::string messageAfterClose = "hello";
        tcpkit::TcpSocket::Status sendAfterCloseStatus = clientSocket.sendMessage(messageAfterClose.data(), (int)messageAfterClose.size());

        REQUIRE_MSG(sendAfterCloseStatus == tcpkit::TcpSocket::Status::ERROR, clientSocket.lastErrorMessage());
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }
}

TEST(TcpSocket_RemoteClose_SendFail) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            acceptedSocketOptional->close();
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional = tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);

        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());
        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

        testutil::sleepMs(100);
        const std::string msg = "hello";
        tcpkit::TcpSocket::Status sendAfterCloseStatus = clientSocket.sendMessage(msg.data(), msg.size());

        REQUIRE_MSG(sendAfterCloseStatus == tcpkit::TcpSocket::Status::CLOSED, clientSocket.lastErrorMessage());
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }
}

TEST(TcpSocket_RemoteClose_RecvFail) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            acceptedSocketOptional->close();
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional = tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);

        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());
        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

        char buff[10] = {};
        int recvdMsgLen = 0;
        tcpkit::TcpSocket::Status sendAfterCloseStatus = clientSocket.recvMessage(buff, sizeof(buff), recvdMsgLen);

        REQUIRE_MSG(sendAfterCloseStatus == tcpkit::TcpSocket::Status::CLOSED, clientSocket.lastErrorMessage());
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }
}

TEST(TcpSocket_RecvMessage_Timeout_ReturnsTimedOut) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            // Do nothing: hold the connection open without sending.
            testutil::sleepMs(300);
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional = tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);
        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());

        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;


        REQUIRE_MSG(clientSocket.setRecvTimeout(100), clientSocket.lastErrorMessage());

        char receiveBuffer[64];
        int receivedLength = 0;

        tcpkit::TcpSocket::Status receiveStatus =
            clientSocket.recvMessage(receiveBuffer, (int)sizeof(receiveBuffer), receivedLength);

        REQUIRE_MSG(receiveStatus == tcpkit::TcpSocket::Status::TIMED_OUT, clientSocket.lastErrorMessage());
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }
}

TEST(TcpSocket_RecvMessage_Cancel_ReturnsCancelled) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            testutil::sleepMs(300);
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional = tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);
        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());

        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

        tcpkit::TcpCancelToken cancelToken;

        std::thread cancelThread([&] { 
          testutil::sleepMs(50); 
          cancelToken.cancel(); 
        });

        char receiveBuffer[64];
        int receivedLength = 0;

        tcpkit::TcpSocket::Status receiveStatus = clientSocket.recvMessage(receiveBuffer, (int)sizeof(receiveBuffer), receivedLength, &cancelToken);

        cancelThread.join();

        REQUIRE_MSG(receiveStatus == tcpkit::TcpSocket::Status::CANCELLED, clientSocket.lastErrorMessage());
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }
}

TEST(TcpSocket_LargeMessage_RoundTrip_SendMessage_RecvMessage) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    const int payloadSizeBytes = 2 * 1024 * 1024; // 2 MB
    std::string clientPayload;
    clientPayload.resize(payloadSizeBytes);

    for (int index = 0; index < payloadSizeBytes; ++index) {
        clientPayload[index] = (char)(index % 251);
    }

    std::string serverReceivedPayload;
    std::string clientReceivedPayload;

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            tcpkit::TcpSocket& serverSocket = *acceptedSocketOptional;

            std::string receiveBuffer;
            receiveBuffer.resize(payloadSizeBytes);

            int receivedLength = 0;
            tcpkit::TcpSocket::Status receiveStatus =
                serverSocket.recvMessage(receiveBuffer.data(), (int)receiveBuffer.size(), receivedLength);

            REQUIRE_MSG(receiveStatus == tcpkit::TcpSocket::Status::OK, serverSocket.lastErrorMessage());
            REQUIRE_MSG(receivedLength == payloadSizeBytes, serverSocket.lastErrorMessage());

            serverReceivedPayload.assign(receiveBuffer.data(), receiveBuffer.data() + receivedLength);

            tcpkit::TcpSocket::Status sendStatus =
                serverSocket.sendMessage(serverReceivedPayload.data(), (int)serverReceivedPayload.size());

            REQUIRE_MSG(sendStatus == tcpkit::TcpSocket::Status::OK, serverSocket.lastErrorMessage());
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional = tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);
        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());

        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

        tcpkit::TcpSocket::Status sendStatus =
            clientSocket.sendMessage(clientPayload.data(), (int)clientPayload.size());

        REQUIRE_MSG(sendStatus == tcpkit::TcpSocket::Status::OK, clientSocket.lastErrorMessage());

        std::string receiveBuffer;
        receiveBuffer.resize(payloadSizeBytes);

        int receivedLength = 0;
        tcpkit::TcpSocket::Status receiveStatus =
            clientSocket.recvMessage(receiveBuffer.data(), (int)receiveBuffer.size(), receivedLength);

        REQUIRE_MSG(receiveStatus == tcpkit::TcpSocket::Status::OK, clientSocket.lastErrorMessage());
        REQUIRE_MSG(receivedLength == payloadSizeBytes, clientSocket.lastErrorMessage());

        clientReceivedPayload.assign(receiveBuffer.data(), receiveBuffer.data() + receivedLength);

        REQUIRE_EQ(clientReceivedPayload, clientPayload);
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }

    REQUIRE_EQ(serverReceivedPayload, clientPayload);
}

TEST(TcpListener_MultiClient_Sequential_Echo) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    constexpr int clientCount = 10;

    std::string serverThreadFailureMessage;
    std::atomic_bool serverThreadReady{false};

    std::thread serverThread([&] {
        try {
            serverThreadReady.store(true, std::memory_order_release);

            for (int clientIndex = 0; clientIndex < clientCount; ++clientIndex) {
                auto acceptedSocketOptional = serverListener.accept(5000);
                REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

                tcpkit::TcpSocket& serverSocket = *acceptedSocketOptional;

                char serverReceiveBuffer[256];
                int serverReceivedLength = 0;

                tcpkit::TcpSocket::Status receiveStatus =
                    serverSocket.recvMessage(serverReceiveBuffer, (int)sizeof(serverReceiveBuffer), serverReceivedLength);

                REQUIRE_MSG(receiveStatus == tcpkit::TcpSocket::Status::OK, serverSocket.lastErrorMessage());

                tcpkit::TcpSocket::Status sendStatus =
                    serverSocket.sendMessage(serverReceiveBuffer, serverReceivedLength);

                REQUIRE_MSG(sendStatus == tcpkit::TcpSocket::Status::OK, serverSocket.lastErrorMessage());

                serverSocket.close();
            }
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    while (!serverThreadReady.load(std::memory_order_acquire)) {
        testutil::sleepMs(1);
    }

    std::exception_ptr clientFailure;

    try {
        for (int clientIndex = 0; clientIndex < clientCount; ++clientIndex) {
            tcpkit::TcpError connectError;
            auto clientSocketOptional =
                tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);

            REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());
            tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

            std::string clientMessage = "client-" + std::to_string(clientIndex);

            tcpkit::TcpSocket::Status sendStatus =
                clientSocket.sendMessage(clientMessage.data(), (int)clientMessage.size());

            REQUIRE_MSG(sendStatus == tcpkit::TcpSocket::Status::OK, clientSocket.lastErrorMessage());

            char clientReceiveBuffer[256];
            int clientReceivedLength = 0;

            tcpkit::TcpSocket::Status receiveStatus =
                clientSocket.recvMessage(clientReceiveBuffer, (int)sizeof(clientReceiveBuffer), clientReceivedLength);

            REQUIRE_MSG(receiveStatus == tcpkit::TcpSocket::Status::OK, clientSocket.lastErrorMessage());

            std::string echoedMessage(clientReceiveBuffer, clientReceiveBuffer + clientReceivedLength);
            REQUIRE_EQ(echoedMessage, clientMessage);

            clientSocket.close();
        }
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }
}

TEST(TcpSocket_InvalidHeader_BadMagic_ReturnsErrorAndSetsInvalidHeader) {
    testutil::TcpTestContextGuard tcpContextGuard;
    REQUIRE_MSG(tcpContextGuard.ok(), tcpContextGuard.msg());

    tcpkit::TcpListener serverListener;
    REQUIRE_MSG(testutil::listenOnFreePort(serverListener), serverListener.lastErrorMessage());

    std::string serverPortString = serverListener.port();

    std::string serverThreadFailureMessage;

    std::thread serverThread([&] {
        try {
            auto acceptedSocketOptional = serverListener.accept(2000);
            REQUIRE_MSG(acceptedSocketOptional.has_value(), serverListener.lastErrorMessage());

            tcpkit::TcpSocket& serverSocket = *acceptedSocketOptional;

            std::string bogusHeaderBytes;
            bogusHeaderBytes.resize(tcpkit::TcpHeader::SIZE, '\0');

            const unsigned int bogusMagic = 0xDEADBEEF;
            static_assert(sizeof(bogusMagic) == 4, "Expected 4-byte magic");

            std::memcpy(bogusHeaderBytes.data(), &bogusMagic, sizeof(bogusMagic));

            tcpkit::TcpSocket::Status sendStatus =
                serverSocket.sendAll(bogusHeaderBytes.data(), (int)bogusHeaderBytes.size());

            REQUIRE_MSG(sendStatus == tcpkit::TcpSocket::Status::OK, serverSocket.lastErrorMessage());

            serverSocket.close();
        } catch (const std::exception& exception) {
            serverThreadFailureMessage = exception.what();
        } catch (...) {
            serverThreadFailureMessage = "Unknown exception in server thread";
        }
    });

    std::exception_ptr clientFailure;

    try {
        tcpkit::TcpError connectError;
        auto clientSocketOptional =
            tcpkit::TcpSocket::connect("127.0.0.1", serverPortString.c_str(), &connectError);

        REQUIRE_MSG(clientSocketOptional.has_value(), connectError.getMsg());
        tcpkit::TcpSocket& clientSocket = *clientSocketOptional;

        char receiveBuffer[64];
        int receivedLength = 0;

        tcpkit::TcpSocket::Status receiveStatus =
            clientSocket.recvMessage(receiveBuffer, (int)sizeof(receiveBuffer), receivedLength);

        REQUIRE_MSG(receiveStatus == tcpkit::TcpSocket::Status::ERROR, clientSocket.lastErrorMessage());
        REQUIRE_MSG(clientSocket.lastError().code() == tcpkit::TcpError::Code::INVALID_HEADER,
                    clientSocket.lastErrorMessage());

        clientSocket.close();
    } catch (...) {
        clientFailure = std::current_exception();
    }

    serverThread.join();
    serverListener.close();

    REQUIRE_MSG(serverThreadFailureMessage.empty(), serverThreadFailureMessage);

    if (clientFailure) {
        std::rethrow_exception(clientFailure);
    }
}

int main() {
    return minitest::run_all();
}
