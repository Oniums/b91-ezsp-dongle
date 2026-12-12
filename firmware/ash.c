/**
 * @file ash.c
 * ASH v2 串口收发、确认窗口和重发定时.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-10
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
/* C 标准库 */
#include <string.h>

/* 项目接口 */
#include "ash.h"

/* ASH v2, a one-frame transmit window. Keep the original payload until its ACK. */
enum
{
    FLAG = 0x7e,
    ESC = 0x7d,
    CANCEL = 0x1a,
    SUBSTITUTE = 0x18,
    CALLBACK_SLOTS = 20
};
struct AshPacket
{
    unsigned length;
    uint8_t bytes[ASH_MTU];
};
static struct AshPacket callbacks[CALLBACK_SLOTS];
static struct AshPacket response;
static bool response_queued;
static bool sending_response;
static unsigned first;
static unsigned count;
static uint8_t rx[ASH_MTU + 3];
static uint8_t wire[1024];
static unsigned used;
static unsigned head;
static unsigned tail;
static uint8_t next_rx;
static uint8_t next_tx;
static uint8_t retries;
static bool connected;
static bool escaped;
static bool discard;
static bool pending;
static bool remote_busy;
static uint32_t now;
static uint32_t last_tx;
static uint32_t busy_since;

static uint16_t crcByte(uint16_t crc, uint8_t b)
{
    crc ^= (uint16_t)b << 8;
    for (unsigned bit = 0; bit < 8; bit++)
    {
        crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1;
    }
    return crc;
}

static void whiten(uint8_t *p, unsigned n)
{
    uint8_t state = 0x42;
    while (n--)
    {
        *p++ ^= state;
        state = (state >> 1) ^ ((state & 1) ? 0xb8 : 0);
    }
}

static void put(uint8_t b)
{
    wire[head] = b;
    head = (head + 1) % sizeof(wire);
}

static void stuff(uint8_t b)
{
    if (b == FLAG || b == ESC || b == CANCEL || b == SUBSTITUTE || b == 0x11 || b == 0x13)
    {
        put(ESC);
        b ^= 0x20;
    }
    put(b);
}

static bool frame(uint8_t ctrl, const uint8_t *p, unsigned n)
{
    if ((tail + sizeof(wire) - head - 1) % sizeof(wire) < 2 * (n + 3) + 1)
    {
        return false;
    }
    uint16_t crc = crcByte(0xffff, ctrl);
    stuff(ctrl);
    for (unsigned i = 0; i < n; i++)
    {
        crc = crcByte(crc, p[i]);
        stuff(p[i]);
    }
    stuff(crc >> 8);
    stuff(crc);
    put(FLAG);
    return true;
}

static void transmit(bool retry)
{
    if (!connected || (!response_queued && !count) || (!retry && remote_busy))
    {
        return;
    }
    /* 重发必须使用原帧，即便期间有新的同步应答到达。 */
    bool use_response = retry ? sending_response : response_queued;
    struct AshPacket *packet = use_response ? &response : &callbacks[first];
    if (frame((next_tx << 4) | (retry ? 8 : 0) | next_rx, packet->bytes, packet->length))
    {
        sending_response = use_response;
        pending = true;
        last_tx = now;
        if (retry)
        {
            retries++;
        }
    }
}

bool ashCallbackQueueFull(void)
{
    return count == CALLBACK_SLOTS;
}

bool ash_send(const uint8_t *data, unsigned length, bool callback)
{
    if (!connected || !length || length > ASH_MTU || (callback ? ashCallbackQueueFull() : response_queued))
    {
        return false;
    }
    struct AshPacket *packet = &response;
    if (callback)
    {
        packet = &callbacks[(first + count) % CALLBACK_SLOTS];
        count++;
    }
    else
    {
        response_queued = true;
    }
    memcpy(packet->bytes, data, length);
    whiten(packet->bytes, length);
    packet->length = length;
    if (!pending)
    {
        transmit(false);
    }
    return true;
}

void ash_poll(uint32_t now_ms)
{
    now = now_ms;
    if (remote_busy && now - busy_since >= 1000)
    {
        remote_busy = false;
    }
    if (!connected)
    {
        return;
    }
    if (pending && now - last_tx >= 1600)
    {
        if (retries < 5)
        {
            transmit(true);
        }
        else
        {
            const uint8_t error[] = {2, 0x51};
            if (frame(0xc2, error, sizeof(error)))
            {
                connected = false;
                ezsp_reset();
            }
        }
    }
    else if (!pending)
    {
        transmit(false);
    }
}

static void process(void)
{
    if (used < 3 || discard || escaped)
    {
        return;
    }
    uint16_t crc = 0xffff;
    for (unsigned i = 0; i < used; i++)
    {
        crc = crcByte(crc, rx[i]);
    }
    uint8_t ctrl = rx[0];
    if (crc)
    {
        if (connected && !(ctrl & 0x80))
        {
            frame(0xa0 | next_rx, 0, 0);
        }
        return;
    }
    if (ctrl == 0xc0 && used == 3)
    {
        first = count = head = tail = retries = next_rx = next_tx = 0;
        pending = remote_busy = response_queued = sending_response = false;
        connected = true;
        ezsp_reset();
        put(CANCEL);
        const uint8_t reset[] = {2, 0x0b};
        frame(0xc1, reset, sizeof(reset));
        return;
    }
    if (!connected)
    {
        return;
    }
    bool data = !(ctrl & 0x80);
    bool nak = (ctrl & 0xf0) == 0xa0;
    if (data ? used < 6 : (used != 3 || (!nak && (ctrl & 0xf0) != 0x80)))
    {
        return;
    }
    uint8_t ack = ctrl & 7;
    if (ack != next_tx)
    {
        if (!pending || ack != ((next_tx + 1) & 7))
        {
            return;
        }
        if (sending_response)
        {
            response_queued = false;
        }
        else
        {
            first = (first + 1) % CALLBACK_SLOTS;
            count--;
        }
        next_tx = ack;
        retries = 0;
        pending = false;
    }
    if (!data)
    {
        remote_busy = (ctrl & 8) != 0;
        busy_since = now;
        if (nak && pending)
        {
            transmit(true);
        }
    }
    else if ((ctrl >> 4) == next_rx && !response_queued)
    {
        next_rx = (next_rx + 1) & 7;
        frame(0x80 | next_rx, 0, 0);
        whiten(rx + 1, used - 3);
        ezsp_command(rx + 1, used - 3);
    }
    else
    {
        bool duplicate = (ctrl & 8) && ((ctrl >> 4) == ((next_rx + 7) & 7));
        frame((duplicate ? 0x80 : 0xa0) | next_rx, 0, 0);
    }
    if (!pending)
    {
        transmit(false);
    }
}

void ash_receive(const uint8_t *data, unsigned length)
{
    while (length--)
    {
        uint8_t b = *data++;
        if (b == FLAG || b == CANCEL)
        {
            if (b == FLAG)
            {
                process();
            }
            used = 0;
            escaped = discard = false;
        }
        else if (b == SUBSTITUTE)
        {
            discard = true;
        }
        else if (b == 0x11 || b == 0x13 || discard)
        {
            continue;
        }
        else if (b == ESC && !escaped)
        {
            escaped = true;
        }
        else if (used < sizeof(rx))
        {
            rx[used++] = escaped ? b ^ 0x20 : b;
            escaped = false;
        }
        else
        {
            discard = true;
        }
    }
}

unsigned ash_read_tx(uint8_t *out, unsigned capacity)
{
    unsigned n = 0;
    while (n < capacity && tail != head)
    {
        out[n++] = wire[tail];
        tail = (tail + 1) % sizeof(wire);
    }
    return n;
}
