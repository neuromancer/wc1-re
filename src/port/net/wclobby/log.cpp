#include "log.h"

#include <cstdio>
#include <mutex>

#include "wclobby.h"

namespace wcl {

namespace {
std::mutex gLogMutex;
wclobby_log_fn gLogger = nullptr;
}

void Log(int level, const std::string &message)
{
    wclobby_log_fn logger;
    {
        std::lock_guard<std::mutex> lock(gLogMutex);
        logger = gLogger;
    }
    if (logger)
        logger(level, message.c_str());
    else
        std::fprintf(stderr, "wclobby: %s\n", message.c_str());
}

} // namespace wcl

extern "C" void wclobby_set_logger(wclobby_log_fn fn)
{
    std::lock_guard<std::mutex> lock(wcl::gLogMutex);
    wcl::gLogger = fn;
}
