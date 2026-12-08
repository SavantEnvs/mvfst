// Fuzzes quic::decodeAppToken (quic/fizz/server/handshake/AppToken.cpp): the 0-RTT app token a
// server reads back out of a client-presented resumption ticket. On success, re-encode and decode
// again (round trip).
#include <cstddef>
#include <cstdint>
#include <exception>

#include <folly/io/IOBuf.h>
#include <quic/fizz/server/handshake/AppToken.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  auto buf = folly::IOBuf::copyBuffer(data, size);
  try {
    auto token = quic::decodeAppToken(*buf);
    if (token) {
      auto enc = quic::encodeAppToken(*token);
      if (enc) {
        auto again = quic::decodeAppToken(*enc);
        (void)again;
      }
    }
  } catch (const std::exception&) {
    // folly::io::Cursor range errors on truncated input are rejections
  }
  return 0;
}
