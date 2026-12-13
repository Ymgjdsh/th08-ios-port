#include "modern/netplay/MultiNetSession.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <stdio.h>

using namespace th08;

namespace
{
void GiveSocketsTime()
{
#ifdef _WIN32
    Sleep(1);
#else
    usleep(1000);
#endif
}

const char *RunLoopback()
{
    MultiNetSession host;
    MultiNetSession guest;
    const char *loopback = "127.0.0.1";
    const u32 fingerprint = 123;
    const u32 seed = 456;
    const u16 hostButtons = 1;
    const u16 guestButtons = 2;
    MultiNetWelcomePacket::SaveProgress progress[MULTI_NET_SAVE_SHOT_COUNT] = {};
    u32 time = 1;

    if (!host.OpenHost(0, loopback, 0, 2, fingerprint, 100, seed, 3, progress))
        return "host could not bind to loopback";
    if (!host.GetLocalPort() ||
        !guest.OpenGuest(0, loopback, loopback, host.GetLocalPort(), 1, 4, fingerprint, 101))
        return "guest could not open the host endpoint";

    const u32 deadline = time + 700;
    for (; time < deadline && guest.GetState() != MULTI_NET_STATE_CONNECTED; ++time)
    {
        host.Pump(time);
        guest.Pump(time);
        GiveSocketsTime();
    }
    if (host.GetState() != MULTI_NET_STATE_CONNECTED ||
        guest.GetState() != MULTI_NET_STATE_CONNECTED ||
        host.GetSessionId() != guest.GetSessionId() || guest.GetRandomSeed() != seed ||
        host.GetInputDelay() != 4 || guest.GetInputDelay() != 4)
        return "peers did not agree on handshake settings";

    for (u32 frame = 0; frame < 45; ++frame)
    {
        if (frame == 30)
        {
            // Suspend only the guest. This exceeds the former five-second
            // cutoff without losing either peer's socket or input history.
            time += 8000;
            host.Pump(time, true);
            if (host.GetState() != MULTI_NET_STATE_CONNECTED)
                return "host discarded a session during the reconnect window";
            guest.Pump(time, true);
            if (guest.GetState() != MULTI_NET_STATE_CONNECTED)
                return "returning guest discarded its live session";
        }
        if (!host.CaptureLocalInput(frame, hostButtons, MULTI_NET_INVALID_FRAME, 0) ||
            !guest.CaptureLocalInput(frame, guestButtons, MULTI_NET_INVALID_FRAME, 0))
            return "could not send input";
        const u32 inputDeadline = time + 150;
        bool received = false;
        for (; time < inputDeadline; ++time)
        {
            u16 hostP1, hostP2, guestP1, guestP2;
            host.Pump(time, true);
            guest.Pump(time, true);
            if (host.TryGetFrameInputs(frame, &hostP1, &hostP2) &&
                guest.TryGetFrameInputs(frame, &guestP1, &guestP2))
            {
                const u16 expectedP1 = frame < 4 ? 0 : hostButtons;
                const u16 expectedP2 = frame < 4 ? 0 : guestButtons;
                if (hostP1 != expectedP1 || guestP1 != expectedP1 ||
                    hostP2 != expectedP2 || guestP2 != expectedP2)
                    return "peers received different player inputs";
                received = true;
                ++time;
                break;
            }
            GiveSocketsTime();
        }
        if (!received)
            return "a player input did not arrive within the timeout";
    }

    guest.Close(MULTI_NET_DISCONNECT_USER);
    const u32 closeDeadline = time + 150;
    for (; time < closeDeadline && host.GetState() == MULTI_NET_STATE_CONNECTED; ++time)
    {
        host.Pump(time);
        GiveSocketsTime();
    }
    if (host.GetState() != MULTI_NET_STATE_DISCONNECTED ||
        host.GetError() != MULTI_NET_ERROR_REMOTE_CLOSED)
        return "host did not observe the guest disconnect";
    return NULL;
}
} // namespace

int main()
{
    const char *error = RunLoopback();
    if (error != NULL)
    {
        fprintf(stderr, "FAIL: %s\n", error);
        return 1;
    }
    puts("UDP loopback passed: handshake, 45 frames, temporary suspension, explicit disconnect");
    return 0;
}
