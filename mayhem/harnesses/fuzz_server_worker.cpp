// Fuzzes the mvfst server worker's receive path for raw UDP datagrams, before any connection
// exists: QuicServerWorker::handleNetworkData -> health-check tokens, header and long-header
// invariant parsing, Version Negotiation replies, retry-token and new-token decryption
// (TokenGenerator), Retry generation, connection-id decoding (DefaultConnectionIdAlgo), routing
// to an existing or a new connection, and stateless resets for unknown short-header packets.
//
// The worker is set up the way upstream's QuicServerWorkerTest does it
// (quic/server/test/QuicServerTest.cpp): a mock listener UDP socket, a mock socket factory and a
// transport factory that hands out mock QuicServerTransports. The mocks are NiceMocks, so the
// harness sets no expectations; the transports only receive the datagrams the worker routes to
// them. MockQuicTransport has a virtual base, so it cannot be wrapped in NiceMock; gmock's
// verbosity is set to "error" once instead, which only silences uninteresting-call warnings.
// Everything is built fresh for each input. The retry-token and stateless-reset secrets
// are fixed, so a run depends only on its input. The one process-global the worker touches,
// globalUnfinishedHandshakes, goes back to 0 in shutdownAllConnections(), which the fixture's
// destructor calls.
//
// Input: byte 0 = options
//   bit0  set a health-check token ("mvfst-health")
//   bit1  unfinished-handshake limit 0: every new Initial without a valid token gets a Retry
//   bit2  also support QUIC v1 and the v1 alias (default: MVFST only)
//   bit3  reject new connections
// then datagrams, each 1 byte peer index (low 2 bits pick one of 4 client addresses), a 2-byte
// big-endian length and that many bytes (a trailing partial record is delivered as is).
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include <folly/io/async/testing/MockAsyncUDPSocket.h>
#include <folly/portability/GMock.h>
#include <glog/logging.h>
#include <quic/api/test/Mocks.h>
#include <quic/codec/DefaultConnectionIdAlgo.h>
#include <quic/common/events/FollyQuicEventBase.h>
#include <quic/common/udpsocket/FollyQuicAsyncUDPSocket.h>
#include <quic/server/QuicServerWorker.h>
#include <quic/server/test/Mocks.h>
#include <quic/state/test/MockQuicStats.h>

using testing::_;
using testing::NiceMock;
using testing::Return;
using testing::ReturnRef;

namespace {

template <size_t N>
std::array<uint8_t, N> fixedSecret(uint8_t seed) {
  std::array<uint8_t, N> s;
  for (size_t i = 0; i < s.size(); i++) {
    s[i] = uint8_t(seed + i * 7);
  }
  return s;
}

struct WorkerFixture {
  folly::EventBase evb;
  std::shared_ptr<quic::FollyQuicEventBase> qEvb =
      std::make_shared<quic::FollyQuicEventBase>(&evb);
  quic::SocketAddress serverAddr{"111.111.111.111", 44444};
  std::array<quic::SocketAddress, 4> peers{
      quic::SocketAddress("127.0.0.1", 1000),
      quic::SocketAddress("127.0.0.1", 1001),
      quic::SocketAddress("10.0.0.7", 443),
      quic::SocketAddress("::1", 4433)};
  std::unique_ptr<quic::RunState> runState;
  std::unique_ptr<quic::QuicServerWorker> worker;
  std::unique_ptr<NiceMock<quic::MockQuicServerTransportFactory>> factory;
  std::unique_ptr<NiceMock<quic::MockQuicUDPSocketFactory>> socketFactory;
  std::vector<std::shared_ptr<quic::MockQuicTransport>> transports;
  NiceMock<quic::MockConnectionSetupCallback> connSetupCb;
  NiceMock<quic::MockConnectionCallback> connCb;
  bool hasShutdown{false};

  std::shared_ptr<quic::MockQuicTransport> makeTransport() {
    auto mockSock =
        std::make_unique<NiceMock<folly::test::MockAsyncUDPSocketT<>>>(&evb);
    ON_CALL(*mockSock, address()).WillByDefault(ReturnRef(serverAddr));
    auto qSock = std::make_unique<quic::FollyQuicAsyncUDPSocket>(
        qEvb, std::move(mockSock));
    auto t = std::make_shared<quic::MockQuicTransport>(
        qEvb, std::move(qSock), &connSetupCb, &connCb, nullptr);
    ON_CALL(*t, getEventBase()).WillByDefault(Return(qEvb));
    ON_CALL(*t, getOriginalPeerAddress()).WillByDefault(ReturnRef(peers[0]));
    ON_CALL(*t, getPeerAddress()).WillByDefault(ReturnRef(peers[0]));
    ON_CALL(*t, hasShutdown()).WillByDefault(testing::ReturnPointee(&hasShutdown));
    transports.push_back(t);
    return t;
  }

  explicit WorkerFixture(uint8_t opts) {
    quic::TransportSettings settings;
    settings.statelessResetTokenSecret = fixedSecret<quic::kStatelessResetTokenSecretLength>(1);
    settings.retryTokenSecret = fixedSecret<quic::kRetryTokenSecretLength>(101);

    auto sock =
        std::make_unique<NiceMock<folly::test::MockAsyncUDPSocketT<>>>(&evb);
    ON_CALL(*sock, address()).WillByDefault(ReturnRef(serverAddr));
    runState = quic::makeSingleWorkerRunState(&evb);
    worker = std::make_unique<quic::QuicServerWorker>(runState.get(), 0, settings);
    quic::publishSingleWorker(*runState, worker.get());
    if (opts & 4) {
      worker->setSupportedVersions(
          {quic::QuicVersion::MVFST,
           quic::QuicVersion::QUIC_V1,
           quic::QuicVersion::QUIC_V1_ALIAS});
    } else {
      worker->setSupportedVersions({quic::QuicVersion::MVFST});
    }
    worker->setTransportStatsCallback(
        std::make_unique<NiceMock<quic::MockQuicStats>>());
    worker->setSocket(std::move(sock));
    worker->setWorkerId(42);
    worker->setProcessId(quic::ProcessId::ONE);
    worker->setHostId(49);
    worker->setConnectionIdAlgo(std::make_unique<quic::DefaultConnectionIdAlgo>());
    if (opts & 1) {
      worker->setHealthCheckToken("mvfst-health");
    }
    if (opts & 2) {
      worker->setUnfinishedHandshakeLimit([] { return 0; });
    }
    if (opts & 8) {
      worker->rejectNewConnections([](const quic::SocketAddress&) { return true; });
    }

    socketFactory =
        std::make_unique<NiceMock<quic::MockQuicUDPSocketFactory>>();
    ON_CALL(*socketFactory, _make(_, _)).WillByDefault(Return(nullptr));
    worker->setNewConnectionSocketFactory(socketFactory.get());

    factory =
        std::make_unique<NiceMock<quic::MockQuicServerTransportFactory>>();
    ON_CALL(*factory, _make(_, _, _))
        .WillByDefault(testing::Invoke(
            [this](folly::EventBase*,
                   std::unique_ptr<quic::FollyAsyncUDPSocketAlias>&,
                   const quic::SocketAddress&) -> quic::QuicServerTransport::Ptr {
              return makeTransport();
            }));
    worker->setTransportFactory(factory.get());
  }

  void deliver(const quic::SocketAddress& peer, const uint8_t* p, size_t n) {
    quic::ReceivedUdpPacket packet(folly::IOBuf::copyBuffer(p, n));
    packet.peerAddress = peer;
    packet.timings.receiveTimePoint = quic::Clock::now();
    worker->handleNetworkData(packet);
    evb.loopOnce(EVLOOP_NONBLOCK);
  }

  ~WorkerFixture() {
    hasShutdown = true;
    worker->shutdownAllConnections(quic::LocalErrorCode::SHUTTING_DOWN);
    evb.loopOnce(EVLOOP_NONBLOCK);
    worker.reset();
    transports.clear();
  }
};

} // namespace

extern "C" int LLVMFuzzerInitialize(int* argc, char*** argv) {
  testing::InitGoogleMock(argc, *argv);
  GMOCK_FLAG_SET(verbose, "error");
  // Set once, never changed per input: the worker logs every dropped datagram, which only slows
  // the fuzzer down. CHECK failures still report (FATAL is not suppressed).
  FLAGS_minloglevel = google::GLOG_FATAL;
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) {
    return -1;
  }
  try {
    WorkerFixture f(data[0]);
    size_t off = 1;
    for (int n = 0; off < size && n < 64; n++) {
      const auto& peer = f.peers[data[off] & 3];
      off++;
      size_t len = size - off;
      if (len >= 2) {
        size_t want = (size_t(data[off]) << 8) | data[off + 1];
        off += 2;
        len = std::min(want, size - off);
      }
      if (len == 0) {
        continue;
      }
      f.deliver(peer, data + off, len);
      off += len;
    }
  } catch (const std::exception&) {
    // folly/fizz helpers throw on malformed input: rejections.
  }
  return 0;
}
