/* Mozilla's root certificates (certifi's cacert.pem), as PEM text: the lobby
 * server's certificate is checked against them. */
#ifndef SDL_PORT_NET_WCLOBBY_ROOTS_H
#define SDL_PORT_NET_WCLOBBY_ROOTS_H

#include <string>

namespace wcl {

const std::string &RootCertificates();

} // namespace wcl

#endif
