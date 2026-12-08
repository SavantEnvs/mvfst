// Fuzzes mvfst's QUIC frame decoder: quic::decodeRegularPacket (quic/codec/Decode.cpp), i.e. every
// frame type a peer can put in a decrypted packet payload (ACK/ACK_ECN/extended ACK, STREAM, CRYPTO,
// NEW_CONNECTION_ID, PADDING runs, DATAGRAM, KNOB, ...). Input layout:
//   byte 0: packet header kind (short / Initial / Handshake / 0-RTT)
//   byte 1: peer ack delay exponent (CodecParameters requires it non-zero)
//   byte 2: extended-ACK feature mask
//   byte 3: QUIC version selector
//   rest  : the packet payload (frames)
#include <cstddef>
#include <cstdint>
#include <exception>

#include <folly/io/IOBuf.h>
#include <quic/codec/Decode.h>
#include <quic/codec/Types.h>

using namespace quic;

static const QuicVersion kVersions[] = {
    QuicVersion::QUIC_V1,
    QuicVersion::MVFST,
    QuicVersion::QUIC_V1_ALIAS,
    QuicVersion::MVFST_EXPERIMENTAL,
};

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 4) {
    return -1;
  }
  const uint8_t kind = data[0] % 4;
  // Decode.h: "This must not be set to zero."
  const uint8_t ackDelayExponent = (data[1] % 20) + 1;
  const ExtendedAckFeatureMaskType ext = data[2];
  const QuicVersion version = kVersions[data[3] % 4];
  data += 4;
  size -= 4;

  auto src = ConnectionId::createAndMaybeCrash(std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8});
  auto dst = ConnectionId::createAndMaybeCrash(std::vector<uint8_t>{8, 7, 6, 5, 4, 3, 2, 1});
  CodecParameters params(ackDelayExponent, version);
  params.extendedAckFeatures = ext;

  auto build = [&]() -> PacketHeader {
    switch (kind) {
      case 0:
        return PacketHeader(ShortHeader(ProtectionType::KeyPhaseZero, dst, 1));
      case 1:
        return PacketHeader(
            LongHeader(LongHeader::Types::Initial, src, dst, 1, version));
      case 2:
        return PacketHeader(
            LongHeader(LongHeader::Types::Handshake, src, dst, 1, version));
      default:
        return PacketHeader(
            LongHeader(LongHeader::Types::ZeroRtt, src, dst, 1, version));
    }
  };
  try {
    auto res = decodeRegularPacket(
        build(), params, folly::IOBuf::copyBuffer(data, size));
    if (res.has_value()) {
      volatile size_t n = res->frames.size();
      (void)n;
    }
  } catch (const std::exception&) {
    // decode errors that surface as exceptions (folly::io::Cursor range errors) are rejections
  }
  return 0;
}
