#pragma once

#include "MultiNetProtocol.hpp"

namespace th08
{

// A transport-independent gate between decoded network packets and the game
// frame loop. It deliberately does not own sockets or mutate game state.
class MultiNetFrameSync
{
  public:
    MultiNetFrameSync();

    bool Begin(u32 sessionId, u8 localSlot);
    void End();
    bool IsActive() const;
    void SetLocalFrame(u32 frame);

    bool AcceptRemotePacket(const MultiNetInputPacket &packet);
    bool TryGetRemoteInput(u32 frame, u16 *buttons, i16 *dragX = NULL, i16 *dragY = NULL) const;
    u32 GetAcceptedPacketCount() const;
    u32 GetRejectedPacketCount() const;

  private:
    u32 sessionId;
    u32 localFrame;
    u32 acceptedPacketCount;
    u32 rejectedPacketCount;
    u8 localSlot;
    bool active;
    MultiNetInputHistory remoteHistory;
};

} // namespace th08
