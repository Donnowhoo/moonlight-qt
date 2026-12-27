// Keep the pinned upstream submodule pristine. This Windows translation unit
// extends its private send queue using the same locking and packet ownership.
#include "moonlight-common-c/src/Limelight-internal.h"
#include "DesktopBurst.h"

// Only wrap InputStream's send calls. The pinned control stream continues
// to own packet encoding, reliability, queue backpressure and the socket.
static int sendDesktopInput(unsigned char* data, int length, uint8_t channel, uint32_t flags, bool moreData);
#define sendInputPacketOnControlStream sendDesktopInput
#include "moonlight-common-c/src/InputStream.c"
#undef sendInputPacketOnControlStream

#define DESKTOP_REMOTE 0x44545030u
#define DESKTOP_LOCAL  0x44545031u
#define DESKTOP_HOVER  0x44545032u
#define DESKTOP_EXACT  0x44545033u
#define DESKTOP_RELATIVE 0x44545034u

static int sendDesktopInput(unsigned char* data, int length, uint8_t channel, uint32_t flags, bool moreData) {
    // One counter per input sender, including after a disconnect and reconnect.
#ifdef _MSC_VER
    static __declspec(thread) unsigned pending;
#else
    static _Thread_local unsigned pending;
#endif
    bool motion = false;
    if (moreData && encryptedControlStream && channel == CTRL_CHANNEL_MOUSE &&
            (length == sizeof(NV_ABS_MOUSE_MOVE_PACKET) || length == sizeof(NV_REL_MOUSE_MOVE_PACKET))) {
        NV_INPUT_HEADER header;
        memcpy(&header, data, sizeof(header));
        motion = header.magic == LE32(DESKTOP_RELATIVE) || header.magic == LE32(DESKTOP_HOVER) ||
                 header.magic == LE32(DESKTOP_EXACT);
    }
    const int result = sendInputPacketOnControlStream(data, length, channel, flags, moreData);
    if (desktopFlushDue(&pending, motion, moreData, result)) {
        // Non-waiting flush, unlike forcing a reliable send through the retry loop.
        flushInputOnControlStream();
    }
    return result;
}

static int offerDesktopPacket(PPACKET_HOLDER holder) {
    holder->channelId = CTRL_CHANNEL_MOUSE;
    holder->enetPacketFlags = ENET_PACKET_FLAG_RELIABLE;
    int result = LbqOfferQueueItem(&packetQueue, holder, &holder->entry);
    if (result != LBQ_SUCCESS) freePacketHolder(holder);
    return result;
}

// Only after the host advertises ordered deltas. A self-contained packet
// uses the existing reliable mouse FIFO without the legacy 1 ms sleep or
// mutable global accumulator. A button cannot overtake a pending delta.
int LiDesktopRelative(short dx, short dy, int* depth) {
    if (!initialized) return -2;
    PltLockMutex(&packetQueue.mutex);
    *depth = packetQueue.currentSize;
    PltUnlockMutex(&packetQueue.mutex);
    PPACKET_HOLDER holder = allocatePacketHolder(0);
    if (!holder) return -1;
    holder->packet.header.size = BE32(sizeof(NV_REL_MOUSE_MOVE_PACKET) - sizeof(uint32_t));
    holder->packet.header.magic = LE32(DESKTOP_RELATIVE);
    holder->packet.mouseMoveRel.deltaX = BE16(dx);
    holder->packet.mouseMoveRel.deltaY = BE16(dy);
    return offerDesktopPacket(holder);
}

int LiDesktopCursor(int local) {
    if (!initialized) return -2;
    PPACKET_HOLDER holder = allocatePacketHolder(0);
    if (!holder) return -1;
    holder->packet.header.size = BE32(4);
    holder->packet.header.magic = LE32(local ? DESKTOP_LOCAL : DESKTOP_REMOTE);
    return offerDesktopPacket(holder);
}

// Immutable button and drag boundaries. Only replace an adjacent, unsent
// hover on the same surface. Never touch a packet already owned by the sender.
int LiDesktopPosition(short x, short y, short width, short height, int hover, int* depth, int* merged) {
    if (!initialized || width < 2 || height < 2 || x < 0 || y < 0 || x >= width || y >= height) return -2;
    NV_ABS_MOUSE_MOVE_PACKET packet = {0};
    packet.header.size = BE32(sizeof(packet) - sizeof(uint32_t));
    packet.header.magic = LE32(hover ? DESKTOP_HOVER : DESKTOP_EXACT);
    packet.x = BE16(x);
    packet.y = BE16(y);
    packet.width = BE16(width - 1);
    packet.height = BE16(height - 1);
    *merged = 0;
    PltLockMutex(&packetQueue.mutex);
    *depth = packetQueue.currentSize;
    if (hover && packetQueue.tail && !packetQueue.draining && !packetQueue.shutdown) {
        PPACKET_HOLDER tail = (PPACKET_HOLDER)packetQueue.tail->data;
        if (tail->packet.header.magic == packet.header.magic &&
            tail->packet.mouseMoveAbs.width == packet.width &&
            tail->packet.mouseMoveAbs.height == packet.height) {
            tail->packet.mouseMoveAbs = packet;
            *merged = 1;
        }
    }
    PltUnlockMutex(&packetQueue.mutex);
    if (*merged) return 0;
    PPACKET_HOLDER holder = allocatePacketHolder(0);
    if (!holder) return -1;
    holder->packet.mouseMoveAbs = packet;
    return offerDesktopPacket(holder);
}
