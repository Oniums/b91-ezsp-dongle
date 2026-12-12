/** @file update.c
 * 通过 USB 在非活动槽接收 Telink 独立镜像。SPDX-License-Identifier: Apache-2.0
 */
#include "tl_common.h"
#include "ezsp.h"
#include "panel.h"
#include "update.h"

enum
{
    CHUNK = 128,
    HEADER_SIZE = 36,
    BAD = 2,
    FAILED = 0x47,
    BUSY = 0x70
};
static const char target[] = "B91-EZSP/BOARD_B91_DONGLE/APP-v1";
static const u32 marker = 0x544c4e4b;
static u32 active, staging, size, position, tag_offset, reboot_at;
static bool writing, committed;
typedef char SupportedLayout[(BOOT_LOADER_MODE == 0 && APP_IMAGE_ADDR == 0 && FLASH_TLNK_FLAG_OFFSET == 32
                              && FLASH_OTA_IMAGE_MAX_SIZE <= FLASH_ADDR_OF_OTA_IMAGE
                              && FLASH_ADDR_OF_OTA_IMAGE % FLASH_SECTOR_SIZE == 0
                              && FLASH_ADDR_OF_OTA_IMAGE + FLASH_OTA_IMAGE_MAX_SIZE <= NV_BASE_ADDRESS)
                                 ? 1
                                 : -1];

static u32 read32(const u8 *p)
{
    return (u32)get16(p) | ((u32)get16(p + 2) << 16);
}

static bool bootable(u32 base)
{
    u32 value;
    flash_read(base + FLASH_TLNK_FLAG_OFFSET, 4, (u8 *)&value);
    return value == marker;
}

void updateDisconnect(void)
{
    writing = false;
}

void updatePoll(uint32_t now)
{
    if (committed && (s32)(now - reboot_at) >= 0)
    {
        SYSTEM_RESET();
    }
}

static u8 start(const u8 *p)
{
    writing = false;
    const u32 length = read32(p);
    const u32 tag = read32(p + 4);
    if (length < HEADER_SIZE + sizeof(target) + 4 || length > FLASH_OTA_IMAGE_MAX_SIZE
        || tag > length - 4 - sizeof(target))
    {
        return BAD;
    }
    bool primary = bootable(0);
    bool secondary = bootable(FLASH_ADDR_OF_OTA_IMAGE);
    if (primary == secondary)
    {
        return BUSY;
    }
    active = primary ? 0 : FLASH_ADDR_OF_OTA_IMAGE;
    staging = primary ? FLASH_ADDR_OF_OTA_IMAGE : 0;
    size = length;
    tag_offset = tag;
    position = 0;
    writing = true;
    return 0;
}

static u8 append(const u8 *p, unsigned n)
{
    if (!writing || n <= 4 || read32(p) != position)
    {
        return BAD;
    }
    n -= 4;
    if (n != (size - position < CHUNK ? size - position : CHUNK))
    {
        return BAD;
    }
    u8 block[CHUNK];
    memcpy(block, p + 4, n);
    if (!position)
    {
        if (read32(block + 24) != size || read32(block + FLASH_TLNK_FLAG_OFFSET) != marker || block[6] != 0x5d
            || block[7] != 2)
        {
            return BAD;
        }
        block[FLASH_TLNK_FLAG_OFFSET] = 0xff;
    }
    flash_unlock();
    if (!(position % FLASH_SECTOR_SIZE))
    {
        flash_erase(staging + position);
    }
    bool ok = flash_writeWithCheck(staging + position, n, block);
    flash_lock();
    if (!ok)
    {
        writing = false;
        return FAILED;
    }
    position += n;
    return 0;
}

static u8 finish(void)
{
    u8 buf[128];
    if (!writing || position != size)
    {
        return BUSY;
    }
    writing = false;
    flash_read(staging + tag_offset, sizeof(target), buf);
    if (memcmp(buf, target, sizeof(target)))
    {
        return BAD;
    }
    u32 crc = 0xffffffff;
    for (u32 i = 0; i < size - 4;)
    {
        unsigned n = size - 4 - i;
        if (n > sizeof(buf))
        {
            n = sizeof(buf);
        }
        flash_read(staging + i, n, buf);
        if (!i)
        {
            buf[FLASH_TLNK_FLAG_OFFSET] = (u8)marker;
        }
        crc = xcrc32(buf, n, crc);
        i += n;
        if (!(i % FLASH_SECTOR_SIZE))
        {
            drv_wd_clear();
        }
    }
    flash_read(staging + size - 4, 4, buf);
    if (read32(buf) != crc || !bootable(active))
    {
        return FAILED;
    }
    u8 flag = (u8)marker;
    flash_unlock();
    bool ok = flash_writeWithCheck(staging + FLASH_TLNK_FLAG_OFFSET, 1, &flag);
    if (ok && bootable(staging))
    {
        flag = 0;
        ok = flash_writeWithCheck(active + FLASH_TLNK_FLAG_OFFSET, 1, &flag);
    }
    else
    {
        ok = false;
    }
    flash_lock();
    if (!ok)
    {
        return FAILED;
    }
    committed = true;
    reboot_at = radioMillis() + 1000;
    return 0;
}

int updateCommand(const uint8_t *data, unsigned length, uint8_t *out)
{
    out[0] = BAD;
    out[1] = 0;
    if (length < 5 || length != 1u + data[0] || memcmp(data + 1, "B91", 3))
    {
        return 2;
    }
    unsigned n = length - 5;
    switch (data[4])
    {
    case 0:
        if (n)
        {
            break;
        }
        out[0] = 0;
        out[1] = sizeof(target) - 1;
        memcpy(out + 2, target, out[1]);
        return 2 + out[1];
    case 1:
        if (n == 8 && !committed)
        {
            out[0] = start(data + 5);
        }
        break;
    case 2:
        if (!committed)
        {
            out[0] = append(data + 5, n);
        }
        break;
    case 3:
        if (!n && !committed)
        {
            out[0] = finish();
        }
        break;
    default:
        break;
    }
    return 2;
}
