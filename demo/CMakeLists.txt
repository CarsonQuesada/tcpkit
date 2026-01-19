add_executable(EchoClient)
target_sources(EchoClient PRIVATE EchoClient.cpp)
target_link_libraries(EchoClient PRIVATE tcpkit)
set_target_properties(EchoClient PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/out/$<CONFIG>/bin"
)
set_target_properties(EchoClient PROPERTIES
  PDB_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/out/$<CONFIG>/symbols"
)

add_executable(EchoServer)
target_sources(EchoServer PRIVATE EchoServer.cpp)
target_link_libraries(EchoServer PRIVATE tcpkit)
set_target_properties(EchoServer PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/out/$<CONFIG>/bin"
)
set_target_properties(EchoServer PROPERTIES
  PDB_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/out/$<CONFIG>/symbols"
)
