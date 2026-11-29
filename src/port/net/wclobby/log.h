/* wclobby's log: levels as wcnet_log.h's, to the logger the game sets, or
 * to stderr. */
#ifndef SDL_PORT_NET_WCLOBBY_LOG_H
#define SDL_PORT_NET_WCLOBBY_LOG_H

#include <string>

namespace wcl {

enum { LOG_ERROR = 0, LOG_INFO = 1, LOG_EVENT = 2, LOG_CHATTER = 3 };

void Log(int level, const std::string &message);

} // namespace wcl

#endif
