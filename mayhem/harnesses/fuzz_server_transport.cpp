// Fuzzes the mvfst server transport receive path: QuicServerTransport::onNetworkData ->
// QuicReadCodec -> frame decode -> ServerStateMachine (streams, flow control, ACK/loss, connection
// IDs, close) -> the write path that answers. Built on upstream's own test fixture
// (quic/server/test/QuicServerTransportTestUtil.h): a TestingQuicServerTransport over a mock UDP
// socket with FakeServerHandshake and no-op AEAD/header ciphers, so fuzzed datagrams are not
// rejected at decryption.
//
// Input: byte 0 bit0 = complete the (fake) handshake before delivering data (otherwise the server
// sees the datagrams as a fresh, un-accepted connection after accept()); then a sequence of
// datagrams, each a 2-byte big-endian length followed by that many bytes (a trailing partial
// record is delivered as is). The server's connection ID is the fixture's fixed test ID.
#include <cstddef>
#include <cstdint>
#include <exception>

#include <glog/logging.h>
#include <quic/server/test/QuicServerTransportTestUtil.h>

namespace {

class FuzzServerAfterStart : public quic::test::QuicServerTransportAfterStartTestBase {
 public:
  void TestBody() override {}
};

class FuzzServerBeforeStart : public quic::test::QuicServerTransportTestBase {
 public:
  void TestBody() override {}
  void SetUpChild() override {
    server->accept(quic::QuicVersion::QUIC_V1);
  }
};

template <class Fixture>
void run(const uint8_t* data, size_t size) {
  Fixture f;
  f.SetUp();
  size_t off = 0;
  for (int n = 0; off < size && n < 64; n++) {
    size_t len = size - off;
    if (len >= 2) {
      size_t want = (size_t(data[off]) << 8) | data[off + 1];
      off += 2;
      len = std::min(want, size - off);
    }
    if (len == 0) {
      continue;
    }
    auto buf = folly::IOBuf::copyBuffer(data + off, len);
    off += len;
    if (!f.server) {
      break;
    }
    f.deliverDataWithoutErrorCheck(std::move(buf));
  }
  if (f.server) {
    f.server->closeNow(std::nullopt);
    f.loopForWrites();
  }
}

} // namespace

extern "C" int LLVMFuzzerInitialize(int* argc, char*** argv) {
  testing::InitGoogleMock(argc, *argv);
  // Set once, never changed per input: mvfst logs every malformed frame at ERROR via glog, which
  // only slows the fuzzer down. Crashes/CHECK failures still report (FATAL is not suppressed).
  FLAGS_minloglevel = google::GLOG_FATAL;
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) {
    return -1;
  }
  const bool afterHandshake = data[0] & 1;
  try {
    if (afterHandshake) {
      run<FuzzServerAfterStart>(data + 1, size - 1);
    } else {
      run<FuzzServerBeforeStart>(data + 1, size - 1);
    }
  } catch (const std::exception&) {
    // Transport errors surface as exceptions from folly/fizz helpers: rejections.
  }
  return 0;
}
