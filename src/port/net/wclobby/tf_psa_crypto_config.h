/* TF-PSA-Crypto (Mbed TLS 4's crypto) for wclobby: its defaults, made
 * thread-safe, since libdatachannel calls it from several threads. */
#define MBEDTLS_THREADING_C
#define MBEDTLS_THREADING_PTHREAD
