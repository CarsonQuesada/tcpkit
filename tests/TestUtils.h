#pragma once
#include <string>
#include <thread>
#include <chrono>
#include "tcpkit/TcpListener.h"
#include "tcpkit/TcpError.h"
#include "tcpkit/TcpContext.h"

namespace testutil {

struct TcpTestContextGuard {
  std::optional<tcpkit::TcpContext> ctx;
  tcpkit::TcpError err;

  TcpTestContextGuard() {
    ctx = tcpkit::TcpContext::create(&err);
  }

  bool ok() const { return ctx.has_value(); }
  const char* msg() const { return err.getMsg().c_str(); }
};

inline void sleepMs(int ms) {
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

inline bool listenOnFreePort(tcpkit::TcpListener& listener) {
    // Try a high port range.
    for (int portCandidate = 40000; portCandidate <= 45000; ++portCandidate) {
        if (listener.listen(std::to_string(portCandidate).c_str())) {
            return true;
        }
    }

    return false;
}

} // namespace testutil
