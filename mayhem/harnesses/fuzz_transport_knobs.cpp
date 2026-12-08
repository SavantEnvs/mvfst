// Fuzzes quic::parseTransportKnobs (quic/common/TransportKnobs.cpp): the JSON blob a peer sends in a
// KNOB frame, parsed into transport knob settings.
#include <cstddef>
#include <cstdint>
#include <string>

#include <quic/common/TransportKnobs.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  std::string s(reinterpret_cast<const char*>(data), size);
  auto res = quic::parseTransportKnobs(s);
  if (res) {
    volatile size_t n = res->size();
    (void)n;
  }
  return 0;
}
