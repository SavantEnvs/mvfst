// No-op packet protection for the mvfst fuzz harnesses (mayhem/ only, not upstream code).
// Mirrors quic/common/test/AeadTestUtil (createNoOpAead / createNoOpHeaderCipher) without pulling
// in gmock: fuzzed datagrams cannot pass real AEAD, so the codec gets identity ciphers.
#pragma once

#include <quic/codec/PacketNumberCipher.h>
#include <quic/handshake/Aead.h>

namespace mayhem {

class NoOpAead : public quic::Aead {
 public:
  [[nodiscard]] quic::Optional<quic::TrafficKey> getKey() const override {
    return std::nullopt;
  }
  [[nodiscard]] quic::Expected<quic::BufPtr, quic::QuicError> inplaceEncrypt(
      quic::BufPtr&& plaintext,
      const quic::Buf*,
      uint64_t) const override {
    return std::move(plaintext);
  }
  quic::Optional<quic::BufPtr> tryDecrypt(
      quic::BufPtr&& ciphertext,
      const quic::Buf*,
      uint64_t) const override {
    return std::move(ciphertext);
  }
  [[nodiscard]] size_t getCipherOverhead() const override {
    return 0;
  }
};

class NoOpHeaderCipher : public quic::PacketNumberCipher {
 public:
  [[nodiscard]] quic::Expected<void, quic::QuicError> setKey(
      quic::ByteRange) override {
    return {};
  }
  [[nodiscard]] quic::Expected<quic::HeaderProtectionMask, quic::QuicError>
  mask(quic::ByteRange) const override {
    quic::HeaderProtectionMask m{};
    return m;
  }
  [[nodiscard]] size_t keyLength() const override {
    return 16;
  }
  [[nodiscard]] const quic::BufPtr& getKey() const override {
    return key_;
  }

 private:
  quic::BufPtr key_;
};

} // namespace mayhem
