// Fuzzes the QUIC transport-parameters TLS extension decoder (quic/fizz/handshake/
// FizzTransportParameters.h decodeVarintParams via fizz::getClient/Server/TicketExtension) and the
// typed accessors in quic/handshake/TransportParameters.cpp applied to every decoded parameter.
// byte 0 selects the version/extension flavour; the rest is the extension body a peer sends.
#include <cstddef>
#include <cstdint>
#include <exception>

#include <folly/io/IOBuf.h>
#include <quic/fizz/handshake/FizzTransportParameters.h>
#include <quic/handshake/TransportParameters.h>

using namespace quic;

template <class P>
static void inspect(const P& p) {
  for (const auto& param : p.parameters) {
    auto i = getIntegerParameter(param.parameter, p.parameters);
    (void)i;
    auto c = getConnIdParameter(param.parameter, p.parameters);
    (void)c;
    auto t = getStatelessResetTokenParameter(p.parameters);
    (void)t;
  }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) {
    return -1;
  }
  const uint8_t sel = data[0];
  const QuicVersion version =
      (sel & 1) ? QuicVersion::QUIC_V1 : QuicVersion::MVFST;
  std::vector<fizz::Extension> exts;
  fizz::Extension ext;
  ext.extension_type = getQuicTransportParametersExtention(version);
  ext.extension_data = folly::IOBuf::copyBuffer(data + 1, size - 1);
  exts.push_back(std::move(ext));
  try {
    switch ((sel >> 1) % 3) {
      case 0:
        if (auto p = fizz::getClientExtension(exts, version)) {
          inspect(*p);
        }
        break;
      case 1:
        if (auto p = fizz::getServerExtension(exts, version)) {
          inspect(*p);
        }
        break;
      default:
        if (auto p = fizz::getTicketExtension(exts, version)) {
          inspect(*p);
        }
        break;
    }
  } catch (const std::exception&) {
    // cursor range errors on truncated parameters are rejections
  }
  return 0;
}
