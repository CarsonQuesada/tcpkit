
add_library(tcpkit)
target_compile_features(tcpkit PUBLIC cxx_std_20)

target_sources(tcpkit
    PRIVATE
        TcpContext.cpp
        TcpError.cpp
        TcpListener.cpp
        TcpSocket.cpp

    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS 
            ${PROJECT_SOURCE_DIR}/include
        FILES
            ${PROJECT_SOURCE_DIR}/include/tcpkit/TcpContext.h
            ${PROJECT_SOURCE_DIR}/include/tcpkit/TcpError.h
            ${PROJECT_SOURCE_DIR}/include/tcpkit/TcpHeader.h
            ${PROJECT_SOURCE_DIR}/include/tcpkit/TcpListener.h
            ${PROJECT_SOURCE_DIR}/include/tcpkit/TcpSocket.h
            ${PROJECT_SOURCE_DIR}/include/tcpkit/detail/Backend.h
)

target_include_directories(tcpkit
    PUBLIC
        ${PROJECT_SOURCE_DIR}/include
)

if(WIN32)
    target_sources(tcpkit PRIVATE platform/WinTcpBackend.cpp)
    target_link_libraries(tcpkit PUBLIC ws2_32)
else()
    target_sources(tcpkit PRIVATE platform/PosixTcpBackend.cpp)
endif()
