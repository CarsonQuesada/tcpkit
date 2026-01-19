#include "tcpkit/TcpContext.h"

namespace tcpkit {

std::optional<TcpContext> TcpContext::create(TcpError* error)
{
    if (!Backend::startup(error))
        return std::nullopt;

    TcpContext contex;
    contex.token_.reset(reinterpret_cast<int*>(1));
    return contex;
}

} // namespace tcpkit
