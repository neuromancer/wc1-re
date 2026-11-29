#include "roots.h"

/* CMake makes them from cacert.pem, NUL-terminated. */
extern "C" const unsigned char wclobby_roots_pem[];
extern "C" const unsigned long wclobby_roots_pem_size;

namespace wcl {

const std::string &RootCertificates()
{
    static const std::string pem(reinterpret_cast<const char *>(wclobby_roots_pem), wclobby_roots_pem_size - 1);
    return pem;
}

} // namespace wcl
