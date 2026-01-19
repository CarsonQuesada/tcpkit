add_executable(TcpTests)
target_sources(TcpTests PRIVATE Tests.cpp)
target_link_libraries(TcpTests PRIVATE tcpkit)
set_target_properties(TcpTests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/out/$<CONFIG>/bin"
)
set_target_properties(TcpTests PROPERTIES
  PDB_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/out/$<CONFIG>/symbols"
)
