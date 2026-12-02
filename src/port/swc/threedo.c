/* Super Wing Commander's 3DO release: Origin's IDIR packet archive (the 3DO
 * code's packet.c) and 3DO cels. The Mac CMFs were converted from these
 * packets: chunk TYPE/id is packet id - 1 of the member for TYPE. */
#include "threedo.h"

#include <string.h>

/* Each archive member starts with 100 (offset, size) packet slots. */
#define SWC_3DO_PACKETS 100
#define SWC_CCB_PLUTA UINT32_C(0x0000000f)
#define SWC_CCB_BGND UINT32_C(0x00000020)
#define SWC_CCB_PACKED UINT32_C(0x00000200)

typedef struct Swc3doMember {
    char name[33];
    char type[4]; /* The Mac chunk type, or zeros. */
    size_t offset;
    uint32_t size;
} Swc3doMember;

typedef struct Swc3doCel {
    uint32_t flags;
    uint32_t pixc;
    uint32_t pre1;
    unsigned int bpp;
    uint16_t plut[32];
} Swc3doCel;

typedef struct Swc3doBits {
    const uint8_t *data;
    size_t bit;
    size_t end;
} Swc3doBits;

static SwcBuffer swc3doArchive;
static Swc3doMember *swc3doMembers;
static size_t swc3doMemberCount;

static uint32_t SwcBE32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 |
           (uint32_t)bytes[2] << 8 | bytes[3];
}

/* gamedat members keep the PC names the Mac CMF chunk types stand for. */
static int SwcPacketType(const char *member, char type[4])
{
    static const char *const named[][2] = {
        {"briefing.vga", "BRFG"}, {"talking.vga", "TKHD"}, {"talking1.vga", "TKH1"},
        {"recroom.vga", "RCRM"}, {"cockpit.vga", "CKPT"}, {"planets.vga", "PLNT"},
        {"objects.vga", "OBJT"}, {"wingmen.vga", "WGMN"}, {"debris", "DBRS"}
    };
    /* The type's letters, then the member's last digits: module.000 MOD0. */
    static const char *const numbered[][2] = {
        {"module.00", "MOD"}, {"camp.00", "CMP"}, {"briefing.00", "BRF"},
        {"pcship.v", "PC"}, {"shiptype.v", "ST"}, {"ship.v", "SH"}, {"missile.v", "MS"}
    };
    size_t index;
    size_t prefix;
    size_t letters;

    for (index = 0; index < SDL_arraysize(named); index++) {
        if (SDL_strcasecmp(member, named[index][0]) == 0) {
            memcpy(type, named[index][1], 4);
            return 1;
        }
    }
    for (index = 0; index < SDL_arraysize(numbered); index++) {
        prefix = strlen(numbered[index][0]);
        letters = strlen(numbered[index][1]);
        if (SDL_strncasecmp(member, numbered[index][0], prefix) == 0 &&
            strlen(member + prefix) == 4 - letters &&
            SDL_isdigit((unsigned char)member[prefix]) &&
            SDL_isdigit((unsigned char)member[strlen(member) - 1])) {
            memcpy(type, numbered[index][1], letters);
            memcpy(type + letters, member + prefix, 4 - letters);
            return 1;
        }
    }
    return 0;
}

/* 'IDIR', the directory's size, 40-byte entries (name, size, zero), then each
 * member as an 'FDAT' chunk. The directory's last slot holds stray text. */
static int SwcIndex3doArchive(void)
{
    const uint8_t *data = swc3doArchive.data;
    size_t size = swc3doArchive.size;
    size_t position;
    size_t entry;
    size_t entries;
    size_t slot;
    uint32_t memberSize;
    uint32_t offset;
    uint32_t length;
    Swc3doMember *member;

    if (size < 8 || memcmp(data, "IDIR", 4) != 0 || SwcBE32(data + 4) > size - 8)
        return SDL_SetError("Invalid 3DO packet archive");
    entries = SwcBE32(data + 4) / 40;
    swc3doMembers = SDL_calloc(entries != 0 ? entries : 1, sizeof(*swc3doMembers));
    if (swc3doMembers == NULL)
        return SDL_OutOfMemory();
    position = 8 + (size_t)SwcBE32(data + 4);
    for (entry = 0; entry < entries; entry++) {
        memberSize = SwcBE32(data + 8 + entry * 40 + 32);
        if (size - position < 8 || memcmp(data + position, "FDAT", 4) != 0 ||
            SwcBE32(data + position + 4) != memberSize || memberSize > size - position - 8)
            break;
        member = &swc3doMembers[swc3doMemberCount++];
        memcpy(member->name, data + 8 + entry * 40, 32);
        member->offset = position + 8;
        member->size = memberSize;
        if (SwcPacketType(member->name, member->type) && memberSize < SWC_3DO_PACKETS * 8)
            return SDL_SetError("3DO packet table is truncated: %s", member->name);
        for (slot = 0; member->type[0] != '\0' && slot < SWC_3DO_PACKETS; slot++) {
            offset = SwcBE32(data + member->offset + slot * 8);
            length = SwcBE32(data + member->offset + slot * 8 + 4);
            if (offset > memberSize || length > memberSize - offset)
                return SDL_SetError("3DO packet %u is outside %s", (unsigned int)slot,
                                    member->name);
        }
        position = member->offset + memberSize;
    }
    if (swc3doMemberCount == 0)
        return SDL_SetError("The 3DO packet archive is empty");
    return 0;
}

int SwcIs3doArchive(const char *path)
{
    SDL_RWops *file = SDL_RWFromFile(path, "rb");
    char tag[4];
    int archive;

    if (file == NULL) {
        SDL_ClearError();
        return 0;
    }
    archive = SDL_RWread(file, tag, 1, 4) == 4 && memcmp(tag, "IDIR", 4) == 0;
    SDL_RWclose(file);
    return archive;
}

int SwcOpen3doArchive(const char *path)
{
    SDL_RWops *file;

    SwcClose3doArchive();
    file = SDL_RWFromFile(path, "rb");
    if (file == NULL)
        return -1;
    swc3doArchive.data = SDL_LoadFile_RW(file, &swc3doArchive.size, 1);
    if (swc3doArchive.data == NULL || SwcIndex3doArchive() != 0) {
        SwcClose3doArchive();
        return -1;
    }
    return 0;
}

void SwcClose3doArchive(void)
{
    SDL_free(swc3doArchive.data);
    SDL_zero(swc3doArchive);
    SDL_free(swc3doMembers);
    swc3doMembers = NULL;
    swc3doMemberCount = 0;
}

int SwcUsing3doArchive(void)
{
    return swc3doMemberCount != 0;
}

int SwcOpen3doPackets(SwcCmf *cmf)
{
    const Swc3doMember *member;
    SwcChunkInfo *chunk;
    size_t index;
    size_t slot;
    size_t pass;
    size_t count = 0;
    uint32_t offset;

    memset(cmf, 0, sizeof(*cmf));
    if (!SwcUsing3doArchive())
        return SDL_SetError("No 3DO packet archive is open");
    /* Count, then fill. An empty slot has offset zero, as packet.c reads. */
    for (pass = 0; pass < 2; pass++) {
        for (index = 0; index < swc3doMemberCount; index++) {
            member = &swc3doMembers[index];
            for (slot = 0; member->type[0] != '\0' && slot < SWC_3DO_PACKETS; slot++) {
                offset = SwcBE32(swc3doArchive.data + member->offset + slot * 8);
                if (offset == 0)
                    continue;
                if (pass == 1) {
                    chunk = &cmf->chunks[count];
                    memcpy(chunk->type, member->type, 4);
                    chunk->id = (uint32_t)slot + 1;
                    chunk->offset = (uint32_t)(member->offset + offset);
                    chunk->size = SwcBE32(swc3doArchive.data + member->offset + slot * 8 + 4);
                }
                count++;
            }
        }
        if (pass == 0) {
            cmf->chunks = SDL_calloc(count != 0 ? count : 1, sizeof(*cmf->chunks));
            if (cmf->chunks == NULL)
                return SDL_OutOfMemory();
            cmf->chunkCount = count;
            count = 0;
        }
    }
    cmf->packets = 1;
    return 0;
}

static uint32_t SwcRead3doBits(Swc3doBits *bits, unsigned int count)
{
    uint32_t value = 0;

    while (count-- > 0) {
        value <<= 1;
        if (bits->bit < bits->end)
            value |= (uint32_t)(bits->data[bits->bit >> 3] >> (7 - (bits->bit & 7))) & 1;
        bits->bit++;
    }
    return value;
}

/* The cel engine's pixel path: the PLUT (8-bit coded pixels also carry a
 * multiplier in their top bits), transparency of colour zero, then the half
 * of the pixel processor control (PIXC) that the P mode selects. The cels
 * here always multiply the cel's own pixel. The result is premultiplied
 * ARGB; its alpha is what stays of the frame buffer: none, half, or all for
 * light added on top. */
static uint32_t SwcShade3doPixel(const Swc3doCel *cel, uint32_t value)
{
    static const unsigned int divisors[4] = {4, 1, 2, 3};
    unsigned int channels[3];
    unsigned int pixelScale = 8;
    unsigned int scale;
    unsigned int second;
    unsigned int half;
    unsigned int index;
    unsigned int out;
    uint32_t color;
    uint32_t control;
    uint32_t pmode;
    uint32_t entry;

    if (cel->bpp == 16) {
        color = value & 0x7fff;
        pmode = value >> 15;
    } else {
        if (cel->bpp == 8)
            pixelScale = (value >> 5) + 1;
        entry = cel->plut[cel->bpp >= 6 ? value & 31 :
            (value | (cel->flags & SWC_CCB_PLUTA) << cel->bpp) & 31];
        color = entry & 0x7fff;
        pmode = cel->bpp == 6 ? (value >> 5) & 1 : entry >> 15;
    }
    if (color == 0 && (cel->flags & SWC_CCB_BGND) == 0)
        return 0;
    control = pmode != 0 ? cel->pixc >> 16 : cel->pixc & 0xffff;
    scale = ((control >> 13) & 3) == 1 ? pixelScale : ((control >> 10) & 7) + 1;
    second = (control >> 6) & 3;
    half = control & 1;
    channels[0] = (color >> 10) & 31;
    channels[1] = (color >> 5) & 31;
    channels[2] = color & 31;
    for (index = 0; index < 3; index++) {
        out = (channels[index] * scale) >> divisors[(control >> 8) & 3];
        if (second == 1)
            out += ((control >> 1) & 31) >> half;
        else if (second == 3)
            out += channels[index] >> half;
        if (out > 31)
            out = 31;
        channels[index] = out << 3 | out >> 2;
    }
    return (uint32_t)(second != 2 ? 255 : half != 0 ? 128 : 0) << 24 |
           channels[0] << 16 | channels[1] << 8 | channels[2];
}

static void SwcPut3doPixel(uint8_t *pixels, size_t index, uint32_t argb)
{
    pixels[index * 4] = (uint8_t)(argb >> 24);
    pixels[index * 4 + 1] = (uint8_t)(argb >> 16);
    pixels[index * 4 + 2] = (uint8_t)(argb >> 8);
    pixels[index * 4 + 3] = (uint8_t)argb;
}

/* Packed rows start with their length in words, less two: ten bits for 8
 * and 16 bpp, eight below. Packets follow, a 2-bit type and a 6-bit count
 * less one: end of row, literal pixels, transparent pixels, or one pixel
 * repeated. Unpacked rows are PRE1's word offset, plus two, apart. */
static void SwcDecode3doFrame(const Swc3doCel *cel, const uint8_t *data, size_t size,
                              int width, int height, uint8_t *pixels)
{
    Swc3doBits bits;
    size_t row = 0;
    size_t next;
    uint32_t type;
    uint32_t count;
    uint32_t argb = 0;
    int x;
    int y;

    memset(pixels, 0, (size_t)width * height * 4);
    bits.data = data;
    for (y = 0; y < height && row < size; y++) {
        if ((cel->flags & SWC_CCB_PACKED) == 0) {
            next = row + (((cel->pre1 >> 16) & (cel->bpp >= 8 ? 0xff : 0x3ff)) + 2) * 4;
            bits.bit = row * 8;
            bits.end = SDL_min(next, size) * 8;
            for (x = 0; x < width; x++)
                SwcPut3doPixel(pixels, (size_t)y * width + x,
                               SwcShade3doPixel(cel, SwcRead3doBits(&bits, cel->bpp)));
            row = next;
            continue;
        }
        if (cel->bpp >= 8) {
            if (size - row < 2)
                break;
            next = row + ((((size_t)data[row] << 8 | data[row + 1]) & 0x3ff) + 2) * 4;
            bits.bit = (row + 2) * 8;
        } else {
            next = row + ((size_t)data[row] + 2) * 4;
            bits.bit = (row + 1) * 8;
        }
        bits.end = SDL_min(next, size) * 8;
        x = 0;
        while (x < width) {
            type = SwcRead3doBits(&bits, 2);
            count = SwcRead3doBits(&bits, 6) + 1;
            if (type == 0)
                break;
            if (type == 2) {
                x += (int)count;
                continue;
            }
            if (type == 3)
                argb = SwcShade3doPixel(cel, SwcRead3doBits(&bits, cel->bpp));
            for (; count > 0 && x < width; count--, x++) {
                if (type == 1)
                    argb = SwcShade3doPixel(cel, SwcRead3doBits(&bits, cel->bpp));
                SwcPut3doPixel(pixels, (size_t)y * width + x, argb);
            }
        }
        row = next;
    }
}

/* Origin's HRET chunk holds each frame's x, y, width and height; frames
 * without one take the CCB's position and size. */
static void SwcGet3doRect(const uint8_t *ccb, const uint8_t *hret, size_t hretCount,
                          size_t frame, int32_t rect[4])
{
    int index;

    if (frame < hretCount) {
        for (index = 0; index < 4; index++)
            rect[index] = (int32_t)SwcBE32(hret + frame * 16 + index * 4);
        return;
    }
    rect[0] = (int32_t)SwcBE32(ccb + 28) >> 16;
    rect[1] = (int32_t)SwcBE32(ccb + 32) >> 16;
    rect[2] = (int32_t)SwcBE32(ccb + 72);
    rect[3] = (int32_t)SwcBE32(ccb + 76);
}

/* A cel packet: an optional ANIM header, one CCB, an optional PLUT, then a
 * PDAT for each frame and Origin's XTRA, HRET and CTPT chunks. The frame set
 * matches the Mac's, each frame SWC_FRAME_ARGB. */
static int SwcConvert3doCels(const uint8_t *packet, size_t size, SwcBuffer *set)
{
    static const unsigned int depths[8] = {0, 1, 2, 4, 6, 8, 16, 0};
    const uint8_t *ccb = NULL;
    const uint8_t *hret = NULL;
    size_t hretCount = 0;
    size_t frameCount = 0;
    size_t frame = 0;
    size_t position;
    size_t chunkSize;
    size_t total = 4;
    size_t payload;
    size_t index;
    int32_t rect[4];
    uint8_t *cursor;
    Swc3doCel cel;

    memset(&cel, 0, sizeof(cel));
    for (position = 0; size - position >= 8; position += chunkSize) {
        chunkSize = SwcBE32(packet + position + 4);
        if (chunkSize < 8 || chunkSize > size - position)
            break;
        if (memcmp(packet + position, "CCB ", 4) == 0 && chunkSize >= 80 && ccb == NULL) {
            ccb = packet + position;
        } else if (memcmp(packet + position, "PLUT", 4) == 0 && chunkSize >= 12) {
            for (index = 0; index < 32 && index < SwcBE32(packet + position + 8) &&
                 12 + index * 2 + 2 <= chunkSize; index++)
                cel.plut[index] = (uint16_t)(packet[position + 12 + index * 2] << 8 |
                                             packet[position + 13 + index * 2]);
        } else if (memcmp(packet + position, "HRET", 4) == 0) {
            hret = packet + position + 8;
            hretCount = (chunkSize - 8) / 16;
        } else if (memcmp(packet + position, "PDAT", 4) == 0) {
            frameCount++;
        }
    }
    if (ccb == NULL || frameCount == 0)
        return SDL_SetError("3DO cel packet without a CCB or pixels");
    cel.flags = SwcBE32(ccb + 12);
    cel.pixc = SwcBE32(ccb + 60);
    cel.pre1 = SwcBE32(ccb + 68);
    cel.bpp = depths[SwcBE32(ccb + 64) & 7];
    if (cel.bpp == 0)
        return SDL_SetError("Unsupported 3DO cel depth");
    for (frame = 0; frame < frameCount; frame++) {
        SwcGet3doRect(ccb, hret, hretCount, frame, rect);
        if (rect[0] < INT16_MIN || rect[0] > INT16_MAX || rect[1] < INT16_MIN ||
            rect[1] > INT16_MAX || rect[2] < 0 || rect[2] > 2048 ||
            rect[3] < 0 || rect[3] > 2048)
            return SDL_SetError("Invalid 3DO cel frame %u", (unsigned int)frame);
        total += 14 + (size_t)rect[2] * rect[3] * 4;
    }
    set->data = SDL_malloc(total);
    if (set->data == NULL)
        return SDL_OutOfMemory();
    set->size = total;
    cursor = set->data;
    cursor[0] = (uint8_t)(frameCount >> 24);
    cursor[1] = (uint8_t)(frameCount >> 16);
    cursor[2] = (uint8_t)(frameCount >> 8);
    cursor[3] = (uint8_t)frameCount;
    cursor += 4;
    frame = 0;
    for (position = 0; size - position >= 8 && frame < frameCount; position += chunkSize) {
        chunkSize = SwcBE32(packet + position + 4);
        if (chunkSize < 8 || chunkSize > size - position)
            break;
        if (memcmp(packet + position, "PDAT", 4) != 0)
            continue;
        SwcGet3doRect(ccb, hret, hretCount, frame++, rect);
        cursor[0] = 0;
        cursor[1] = SWC_FRAME_ARGB;
        for (index = 0; index < 4; index++) {
            cursor[2 + index * 2] = (uint8_t)((uint32_t)rect[index] >> 8);
            cursor[3 + index * 2] = (uint8_t)rect[index];
        }
        payload = (size_t)rect[2] * rect[3] * 4;
        cursor[10] = (uint8_t)(payload >> 24);
        cursor[11] = (uint8_t)(payload >> 16);
        cursor[12] = (uint8_t)(payload >> 8);
        cursor[13] = (uint8_t)payload;
        cursor += 14;
        SwcDecode3doFrame(&cel, packet + position + 8, chunkSize - 8,
                          rect[2], rect[3], cursor);
        cursor += payload;
    }
    return 0;
}

int SwcGet3doChunk(const SwcChunkInfo *info, SwcBuffer *chunk)
{
    const uint8_t *packet;

    memset(chunk, 0, sizeof(*chunk));
    if (!SwcUsing3doArchive() || info->offset > swc3doArchive.size ||
        info->size > swc3doArchive.size - info->offset)
        return SDL_SetError("3DO packet %.4s/%u is unavailable", info->type, info->id);
    packet = swc3doArchive.data + info->offset;
    /* Cel packets start with an ANIM header or their CCB. */
    if (info->size >= 8 && (memcmp(packet, "ANIM", 4) == 0 || memcmp(packet, "CCB ", 4) == 0))
        return SwcConvert3doCels(packet, info->size, chunk);
    chunk->data = SDL_malloc(info->size != 0 ? info->size : 1);
    if (chunk->data == NULL)
        return SDL_OutOfMemory();
    if (info->size != 0)
        memcpy(chunk->data, packet, info->size);
    chunk->size = info->size;
    return 0;
}

int SwcRead3doPacket(const char *member, uint32_t index, SwcBuffer *chunk)
{
    SwcChunkInfo info;
    const uint8_t *slot;
    size_t entry;

    memset(chunk, 0, sizeof(*chunk));
    memset(&info, 0, sizeof(info));
    for (entry = 0; entry < swc3doMemberCount; entry++) {
        if (SDL_strcasecmp(swc3doMembers[entry].name, member) != 0)
            continue;
        if (index >= SWC_3DO_PACKETS || swc3doMembers[entry].size < SWC_3DO_PACKETS * 8)
            break;
        slot = swc3doArchive.data + swc3doMembers[entry].offset + index * 8;
        if (SwcBE32(slot) == 0 || SwcBE32(slot) > swc3doMembers[entry].size ||
            SwcBE32(slot + 4) > swc3doMembers[entry].size - SwcBE32(slot))
            break;
        info.id = index + 1;
        info.offset = (uint32_t)(swc3doMembers[entry].offset + SwcBE32(slot));
        info.size = SwcBE32(slot + 4);
        return SwcGet3doChunk(&info, chunk);
    }
    return SDL_SetError("The 3DO archive has no packet %u in %s", index, member);
}

void SwcGet3doUiColors(SDL_Color colors[256])
{
    int index;

    for (index = 0; index < 256; index++)
        colors[index] = (SDL_Color){255, 255, 255, 255};
    colors[0x84] = (SDL_Color){230, 240, 100, 255};
    colors[0xb0] = (SDL_Color){100, 100, 100, 255};
    colors[0xf9] = (SDL_Color){0, 0, 0, 255};
    colors[0xff] = (SDL_Color){0, 0, 0, 255};
}
