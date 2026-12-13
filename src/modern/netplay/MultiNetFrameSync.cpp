#include "MultiNetFrameSync.hpp"

namespace th08
{

namespace
{

// The peer can advance through the buffered input while our main loop
// is between frames. Leave room for its next capture as well.
const u32 MAX_FUTURE_FRAME_DISTANCE = MULTI_NET_MAX_INPUT_DELAY * 2 + 1;
const u32 MAX_PAST_FRAME_DISTANCE =
    MULTI_NET_INPUT_HISTORY_SIZE - 1 - MAX_FUTURE_FRAME_DISTANCE;

bool IsFrameWithinWindow(u32 frame, u32 current)
{
    if (frame >= current)
        return frame - current <= MAX_FUTURE_FRAME_DISTANCE;
    return current - frame <= MAX_PAST_FRAME_DISTANCE;
}

} // namespace

MultiNetFrameSync::MultiNetFrameSync()
    : sessionId(0), localFrame(0), acceptedPacketCount(0), rejectedPacketCount(0),
      localSlot(0), active(false)
{
}

bool MultiNetFrameSync::Begin(u32 newSessionId, u8 newLocalSlot)
{
    End();
    if (newSessionId == 0 || newLocalSlot >= 2)
        return false;

    sessionId = newSessionId;
    localSlot = newLocalSlot;
    active = true;
    return true;
}

void MultiNetFrameSync::End()
{
    sessionId = 0;
    localFrame = 0;
    acceptedPacketCount = 0;
    rejectedPacketCount = 0;
    localSlot = 0;
    active = false;
    remoteHistory.Reset();
}

bool MultiNetFrameSync::IsActive() const
{
    return active;
}

void MultiNetFrameSync::SetLocalFrame(u32 frame)
{
    localFrame = frame;
}

bool MultiNetFrameSync::AcceptRemotePacket(const MultiNetInputPacket &packet)
{
    u32 i;
    u8 expectedSlot;
    u16 previousButtons;
    i16 previousX, previousY;

    if (!active)
    {
        ++rejectedPacketCount;
        return false;
    }

    expectedSlot = static_cast<u8>(localSlot ^ 1);
    if (packet.sessionId != sessionId || packet.senderSlot != expectedSlot ||
        packet.sampleCount == 0 || packet.sampleCount > MULTI_NET_MAX_REDUNDANT_INPUTS ||
        packet.samples[0].frame != packet.latestFrame)
    {
        ++rejectedPacketCount;
        return false;
    }

    // Validate the entire datagram before inserting any sample, so malformed
    // packets cannot partially mutate the history ring.
    for (i = 0; i < packet.sampleCount; ++i)
    {
        if (!IsFrameWithinWindow(packet.samples[i].frame, localFrame) ||
            packet.samples[i].dragX < -1024 || packet.samples[i].dragX > 1024 ||
            packet.samples[i].dragY < -1024 || packet.samples[i].dragY > 1024 ||
            (i != 0 && packet.samples[i].frame >= packet.samples[i - 1].frame))
        {
            ++rejectedPacketCount;
            return false;
        }
        if (remoteHistory.TryGet(packet.samples[i].frame, &previousButtons, &previousX, &previousY) &&
            (previousButtons != packet.samples[i].buttons ||
             previousX != packet.samples[i].dragX || previousY != packet.samples[i].dragY))
        {
            ++rejectedPacketCount;
            return false;
        }
    }

    for (i = 0; i < packet.sampleCount; ++i)
    {
        if (!remoteHistory.Insert(packet.samples[i].frame, packet.samples[i].buttons,
                                  packet.samples[i].dragX, packet.samples[i].dragY))
        {
            ++rejectedPacketCount;
            return false;
        }
    }

    ++acceptedPacketCount;
    return true;
}

bool MultiNetFrameSync::TryGetRemoteInput(u32 frame, u16 *buttons, i16 *dragX, i16 *dragY) const
{
    if (!active || !IsFrameWithinWindow(frame, localFrame))
        return false;
    return remoteHistory.TryGet(frame, buttons, dragX, dragY);
}

u32 MultiNetFrameSync::GetAcceptedPacketCount() const
{
    return acceptedPacketCount;
}

u32 MultiNetFrameSync::GetRejectedPacketCount() const
{
    return rejectedPacketCount;
}

} // namespace th08
