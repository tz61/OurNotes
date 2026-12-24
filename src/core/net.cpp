#include "core/net.h"

#include <csignal>
#include <cstdlib>

namespace on {

void outliveBrokenConnections()
{
#ifndef _WIN32
    struct sigaction now {};
    if (sigaction(SIGPIPE, nullptr, &now) == 0 && !(now.sa_flags & SA_SIGINFO) && now.sa_handler == SIG_DFL)
        std::signal(SIGPIPE, SIG_IGN);
#endif
}

std::string certificateAuthorities()
{
    const char* file = std::getenv("OURNOTES_CA_FILE");
    return file ? file : "";
}

} // namespace on
