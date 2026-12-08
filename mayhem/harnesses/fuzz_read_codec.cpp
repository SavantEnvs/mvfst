// Fuzzes quic::QuicReadCodec (quic/codec/QuicReadCodec.cpp): the full receive path for one UDP
// datagram -- long/short header parse, header (un)protection, packet number decode, coalesced
// packets, retry / version negotiation / stateless reset detection, then every frame decoder in
// Decode.cpp. Packet protection is replaced by identity ciphers (noop_crypto.h) for every
// encryption level so fuzzed bytes reach the frame parsers.
//   byte 0: bit0 node type (server/client), bit1 also try tryParsingVersionNegotiation
//   rest  : the datagram
#include <cstddef>
#include <cstdint>
#include <exception>

#include <folly/io/IOBuf.h>
#include <quic/codec/QuicReadCodec.h>
#include <quic/state/AckStates.h>

#include "noop_crypto.h"

using namespace quic;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) {
    return -1;
  }
  const uint8_t sel = data[0];
  data++;
  size--;
  const QuicNodeType node =
      (sel & 1) ? QuicNodeType::Client : QuicNodeType::Server;
  auto clientCid = ConnectionId::createAndMaybeCrash(std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8});
  auto serverCid = ConnectionId::createAndMaybeCrash(std::vector<uint8_t>{8, 7, 6, 5, 4, 3, 2, 1});

  QuicReadCodec codec(node);
  codec.setCodecParameters(
      CodecParameters(kDefaultAckDelayExponent, QuicVersion::QUIC_V1));
  codec.setClientConnectionId(clientCid);
  codec.setServerConnectionId(serverCid);
  codec.setInitialReadCipher(std::make_unique<mayhem::NoOpAead>());
  codec.setInitialHeaderCipher(std::make_unique<mayhem::NoOpHeaderCipher>());
  codec.setHandshakeReadCipher(std::make_unique<mayhem::NoOpAead>());
  codec.setHandshakeHeaderCipher(std::make_unique<mayhem::NoOpHeaderCipher>());
  codec.setOneRttReadCipher(std::make_unique<mayhem::NoOpAead>());
  codec.setOneRttHeaderCipher(std::make_unique<mayhem::NoOpHeaderCipher>());
  if (node == QuicNodeType::Server) {
    codec.setZeroRttReadCipher(std::make_unique<mayhem::NoOpAead>());
    codec.setZeroRttHeaderCipher(std::make_unique<mayhem::NoOpHeaderCipher>());
  }

  try {
    if (sel & 2) {
      BufQueue vnQueue(folly::IOBuf::copyBuffer(data, size));
      auto vn = codec.tryParsingVersionNegotiation(vnQueue);
      (void)vn;
    }
    AckStates ackStates(0);
    BufQueue queue(folly::IOBuf::copyBuffer(data, size));
    // A datagram may carry several coalesced packets; parse until consumed.
    for (int i = 0; i < 16 && !queue.empty(); i++) {
      size_t before = queue.chainLength();
      auto result = codec.parsePacket(queue, ackStates);
      (void)result;
      if (queue.chainLength() >= before) {
        break;
      }
    }
  } catch (const std::exception&) {
    // folly::io::Cursor range errors are rejections
  }
  return 0;
}
