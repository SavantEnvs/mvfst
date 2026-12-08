// Fuzzes the mvfst client transport receive path: QuicClientTransport(Lite)::onNotifyDataAvailable
// -> onReadData -> Version Negotiation / Retry handling, QuicReadCodec, frame decode,
// ClientStateMachine, and the packets the client builds in reply. Built on upstream's own test
// fixture (quic/fizz/client/test/QuicClientTransportTestUtil.h): a TestingQuicClientTransport over
// a mock UDP socket with FakeOneRttHandshakeLayer and no-op AEAD/header ciphers.
//
// Keys in the before-handshake variant: the real client (ClientHandshake, CipherKind::OneRttWrite /
// OneRttRead) gets its 1-RTT read keys and its 1-RTT write AEAD + header cipher together, when the
// TLS handshake derives them. Upstream's FakeOneRttHandshakeLayer instead puts the 1-RTT read keys
// into the codec at setup and hands the write keys over only on its first doHandshake(). Fed to a
// fuzzer, that lets a 1-RTT packet arrive before the client has write keys: a key-phase flip then
// installs a write AEAD with no header cipher (MVCHECK at QuicClientTransportLite.cpp writeData), and
// HANDSHAKE_DONE confirms a handshake with no write cipher (MVCHECK in handshakeConfirmed). Neither
// state exists with the real handshake, so OneRttKeysTogether holds the 1-RTT read keys back and
// installs them in the same doHandshake() call that installs the write keys.
//
// Input: byte 0 bit0 = complete the (fake) handshake first (otherwise the client has only sent its
// Initial, so the datagrams are what a server answers to a ClientHello: VN, Retry, Initial,
// Handshake); then datagrams, each a 2-byte big-endian length followed by that many bytes (a
// trailing partial record is delivered as is), all from the server's address.
#include <cstddef>
#include <cstdint>
#include <exception>

#include <glog/logging.h>
#include <quic/fizz/client/test/QuicClientTransportTestUtil.h>

namespace {

class FuzzClientAfterStart
    : public quic::test::QuicClientTransportAfterStartTestBase {
 public:
  void TestBody() override {}
  // The fixture keeps `client` protected; expose just what the harness drives.
  bool alive() const {
    return client != nullptr;
  }
  void finish() {
    if (client) {
      client->closeNow(std::nullopt);
      loopForWrites();
    }
  }
};

class OneRttKeysTogether : public quic::test::FakeOneRttHandshakeLayer {
 public:
  using FakeOneRttHandshakeLayer::FakeOneRttHandshakeLayer;

  void holdOneRttReadKeys(
      std::unique_ptr<quic::Aead> read,
      std::unique_ptr<quic::Aead> nextRead,
      std::unique_ptr<quic::PacketNumberCipher> readHeader) {
    heldRead_ = std::move(read);
    heldNextRead_ = std::move(nextRead);
    heldReadHeader_ = std::move(readHeader);
  }

  quic::Expected<void, quic::QuicError> doHandshake(
      std::unique_ptr<folly::IOBuf> buf,
      quic::EncryptionLevel level) override {
    auto result = FakeOneRttHandshakeLayer::doHandshake(std::move(buf), level);
    auto* conn = getClientConn();
    if (heldRead_ && conn->oneRttWriteCipher && conn->oneRttWriteHeaderCipher) {
      setOneRttReadCipher(std::move(heldRead_));
      setNextOneRttReadCipher(std::move(heldNextRead_));
      setOneRttReadHeaderCipher(std::move(heldReadHeader_));
    }
    return result;
  }

 private:
  std::unique_ptr<quic::Aead> heldRead_;
  std::unique_ptr<quic::Aead> heldNextRead_;
  std::unique_ptr<quic::PacketNumberCipher> heldReadHeader_;
};

class FuzzClientBeforeHandshake
    : public quic::test::QuicClientTransportAfterStartTestBase {
 public:
  void TestBody() override {}
  // Same as upstream's setupCryptoLayer(), with OneRttKeysTogether as the fake.
  void setupCryptoLayer() override {
    mockClientHandshake = new OneRttKeysTogether(
        &client->getNonConstConn(), getFizzClientContext());
    client->getNonConstConn().clientHandshakeLayer = mockClientHandshake;
    client->getNonConstConn().handshakeLayer.reset(mockClientHandshake);
    setFakeHandshakeCiphers();
    client->getNonConstConn().transportSettings.canIgnorePathMTU = true;
  }
  // Upstream's setFakeHandshakeCiphers(), except that the 1-RTT read keys wait for the write keys.
  // Handshake keys stay installed up front: that is the state after the server's Initial.
  void setFakeHandshakeCiphers() override {
    auto* h = static_cast<OneRttKeysTogether*>(mockClientHandshake);
    h->setHandshakeReadCipher(quic::test::createNoOpAead());
    h->setHandshakeWriteCipher(quic::test::createNoOpAead());
    h->setOneRttWriteCipher(quic::test::createNoOpAead());
    h->holdOneRttReadKeys(
        quic::test::createNoOpAead(),
        quic::test::createNoOpAead(),
        quic::test::createNoOpHeaderCipherNoThrow());
    h->setHandshakeReadHeaderCipher(quic::test::createNoOpHeaderCipherNoThrow());
    h->setHandshakeWriteHeaderCipher(
        quic::test::createNoOpHeaderCipherNoThrow());
    h->setOneRttWriteHeaderCipher(quic::test::createNoOpHeaderCipherNoThrow());
  }
  // The fixture keeps `client` protected; expose just what the harness drives.
  bool alive() const {
    return client != nullptr;
  }
  void finish() {
    if (client) {
      client->closeNow(std::nullopt);
      loopForWrites();
    }
  }
  void start() override {
    setUpSocketExpectations();
    client->start(&clientConnSetupCallback, &clientConnCallback);
    setConnectionIds();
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
    if (!f.alive()) {
      break;
    }
    f.deliverDataWithoutErrorCheck(quic::ByteRange(data + off, len));
    off += len;
  }
  f.finish();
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
  try {
    if (data[0] & 1) {
      run<FuzzClientAfterStart>(data + 1, size - 1);
    } else {
      run<FuzzClientBeforeHandshake>(data + 1, size - 1);
    }
  } catch (const std::exception&) {
    // Transport errors surface as exceptions from folly/fizz helpers: rejections.
  }
  return 0;
}
