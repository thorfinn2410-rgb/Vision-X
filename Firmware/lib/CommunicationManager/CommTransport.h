// VisionX V1 - Module 9: transport interface for CommunicationManager.
//
// The concrete link (BLE, Wi-Fi socket, ...) is NOT decided yet; no
// implementation of this interface exists in the project. A future adapter
// implements it on top of the radio owned by its own module (e.g. WiFiManager)
// and never lets CommunicationManager start or stop that radio.
//
// Threading: every method is called from the main-loop task. An adapter whose
// library delivers data or connection events from another task must queue
// them and hand them to CommunicationManager from the main loop.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace visionx {

enum class TransportSendResult : uint8_t {
  Sent,    // the transport took the frame (copied or transmitted it); NOT proof of delivery
  Busy,    // temporarily cannot take it (backpressure); try again later, nothing was taken
  Failed,  // cannot send this frame on this link (permanent for the current link)
};

class ICommTransport {
 public:
  virtual ~ICommTransport() {}

  // A peer link exists now and frames can be sent and received.
  virtual bool isReady() const = 0;

  // Changes whenever a new link replaces the previous one (e.g. a counter
  // incremented on every connect). CommunicationManager drops all transfer
  // state of the previous link, including a completed message not yet
  // consumed, when it sees a different value. An adapter MUST report a new
  // value for every new connection, and MUST NOT deliver (receiveFrame())
  // data received on an old connection after it reports the new value:
  // CommunicationManager can only separate links by this value.
  virtual uint32_t linkGeneration() const = 0;

  // Largest complete frame (20-byte header + payload) one sendFrame() may carry
  // on the current link, e.g. derived from the negotiated BLE MTU.
  virtual size_t maxFrameSize() const = 0;

  // Hands over one complete frame. frame is valid only during the call: the
  // transport must copy or transmit it before returning, never keep the pointer.
  virtual TransportSendResult sendFrame(const uint8_t* frame, size_t length) = 0;
};

}  // namespace visionx
