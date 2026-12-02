/* Super Wing Commander's 3DO release: Origin's IDIR archives (the 3DO code's
 * packet.c), 3DO cels and the soundbank's effects. The Mac CMFs were
 * converted from gamedat's packets: chunk TYPE/id is packet id - 1 of the
 * member for TYPE. */
#include "threedo.h"

#include <string.h>

/* Each gamedat member starts with 100 (offset, size) packet slots. */
#define SWC_3DO_PACKETS 100
#define SWC_CCB_PLUTA UINT32_C(0x0000000f)
#define SWC_CCB_BGND UINT32_C(0x00000020)
#define SWC_CCB_PACKED UINT32_C(0x00000200)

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

static SwcIdir swc3doArchive;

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
int SwcOpenIdir(const char *path, SwcIdir *idir)
{
    SDL_RWops *file;
    const uint8_t *data;
    size_t position;
    size_t entry;
    size_t entries;
    uint32_t memberSize;
    SwcIdirMember *member;

    memset(idir, 0, sizeof(*idir));
    file = SDL_RWFromFile(path, "rb");
    if (file == NULL)
        return -1;
    idir->file.data = SDL_LoadFile_RW(file, &idir->file.size, 1);
    if (idir->file.data == NULL)
        return -1;
    data = idir->file.data;
    if (idir->file.size < 8 || memcmp(data, "IDIR", 4) != 0 ||
        SwcBE32(data + 4) > idir->file.size - 8) {
        SwcCloseIdir(idir);
        return SDL_SetError("Invalid 3DO archive: %s", path);
    }
    entries = SwcBE32(data + 4) / 40;
    idir->members = SDL_calloc(entries != 0 ? entries : 1, sizeof(*idir->members));
    if (idir->members == NULL) {
        SwcCloseIdir(idir);
        return SDL_OutOfMemory();
    }
    position = 8 + (size_t)SwcBE32(data + 4);
    for (entry = 0; entry < entries; entry++) {
        memberSize = SwcBE32(data + 8 + entry * 40 + 32);
        if (idir->file.size - position < 8 || memcmp(data + position, "FDAT", 4) != 0 ||
            SwcBE32(data + position + 4) != memberSize ||
            memberSize > idir->file.size - position - 8)
            break;
        member = &idir->members[idir->count++];
        memcpy(member->name, data + 8 + entry * 40, 32);
        member->offset = position + 8;
        member->size = memberSize;
        position = member->offset + memberSize;
    }
    if (idir->count == 0) {
        SwcCloseIdir(idir);
        return SDL_SetError("The 3DO archive is empty: %s", path);
    }
    return 0;
}

void SwcCloseIdir(SwcIdir *idir)
{
    SDL_free(idir->file.data);
    SDL_free(idir->members);
    memset(idir, 0, sizeof(*idir));
}

const SwcIdirMember *SwcFindIdirMember(const SwcIdir *idir, const char *name)
{
    size_t index;

    for (index = 0; index < idir->count; index++) {
        if (SDL_strcasecmp(idir->members[index].name, name) == 0)
            return &idir->members[index];
    }
    return NULL;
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
    const SwcIdirMember *member;
    char type[4];
    size_t index;
    size_t slot;
    uint32_t offset;
    uint32_t length;

    SwcClose3doArchive();
    if (SwcOpenIdir(path, &swc3doArchive) != 0)
        return -1;
    for (index = 0; index < swc3doArchive.count; index++) {
        member = &swc3doArchive.members[index];
        if (!SwcPacketType(member->name, type))
            continue;
        if (member->size < SWC_3DO_PACKETS * 8) {
            SDL_SetError("3DO packet table is truncated: %s", member->name);
            goto fail;
        }
        for (slot = 0; slot < SWC_3DO_PACKETS; slot++) {
            offset = SwcBE32(swc3doArchive.file.data + member->offset + slot * 8);
            length = SwcBE32(swc3doArchive.file.data + member->offset + slot * 8 + 4);
            if (offset > member->size || length > member->size - offset) {
                SDL_SetError("3DO packet %u is outside %s", (unsigned int)slot, member->name);
                goto fail;
            }
        }
    }
    return 0;
fail:
    SwcClose3doArchive();
    return -1;
}

void SwcClose3doArchive(void)
{
    SwcCloseIdir(&swc3doArchive);
}

int SwcUsing3doArchive(void)
{
    return swc3doArchive.count != 0;
}

int SwcOpen3doPackets(SwcCmf *cmf)
{
    const SwcIdirMember *member;
    SwcChunkInfo *chunk;
    char type[4];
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
        for (index = 0; index < swc3doArchive.count; index++) {
            member = &swc3doArchive.members[index];
            if (!SwcPacketType(member->name, type))
                continue;
            for (slot = 0; slot < SWC_3DO_PACKETS; slot++) {
                offset = SwcBE32(swc3doArchive.file.data + member->offset + slot * 8);
                if (offset == 0)
                    continue;
                if (pass == 1) {
                    chunk = &cmf->chunks[count];
                    memcpy(chunk->type, type, 4);
                    chunk->id = (uint32_t)slot + 1;
                    chunk->offset = (uint32_t)(member->offset + offset);
                    chunk->size = SwcBE32(swc3doArchive.file.data + member->offset + slot * 8 + 4);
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
    if (!SwcUsing3doArchive() || info->offset > swc3doArchive.file.size ||
        info->size > swc3doArchive.file.size - info->offset)
        return SDL_SetError("3DO packet %.4s/%u is unavailable", info->type, info->id);
    packet = swc3doArchive.file.data + info->offset;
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
    const SwcIdirMember *entry = SwcFindIdirMember(&swc3doArchive, member);
    const uint8_t *slot;
    SwcChunkInfo info;

    memset(chunk, 0, sizeof(*chunk));
    memset(&info, 0, sizeof(info));
    if (entry == NULL || index >= SWC_3DO_PACKETS || entry->size < SWC_3DO_PACKETS * 8)
        return SDL_SetError("The 3DO archive has no packet %u in %s", index, member);
    slot = swc3doArchive.file.data + entry->offset + index * 8;
    if (SwcBE32(slot) == 0 || SwcBE32(slot) > entry->size ||
        SwcBE32(slot + 4) > entry->size - SwcBE32(slot))
        return SDL_SetError("The 3DO archive has no packet %u in %s", index, member);
    info.id = index + 1;
    info.offset = (uint32_t)(entry->offset + SwcBE32(slot));
    info.size = SwcBE32(slot + 4);
    return SwcGet3doChunk(&info, chunk);
}

/* EA's RefPack: 0x10fb, or 0x11fb before a packed size, then the unpacked
 * size in three bytes and commands that copy literal bytes and repeat
 * earlier output. Writes exactly capacity bytes. */
static int SwcUnpackRefPack(const uint8_t *source, size_t size, uint8_t *output,
                            size_t capacity)
{
    size_t in;
    size_t out = 0;
    size_t literal;
    size_t count;
    size_t distance;
    uint8_t command;

    if (size < 5 || (source[0] & 0xfe) != 0x10 || source[1] != 0xfb)
        return SDL_SetError("Invalid 3DO movie compression");
    in = (source[0] & 1) != 0 ? 8 : 5;
    if (size < in || ((size_t)source[in - 3] << 16 | (size_t)source[in - 2] << 8 |
                      source[in - 1]) != capacity)
        return SDL_SetError("Unexpected 3DO movie record size");
    while (in < size) {
        command = source[in];
        if (command < 0x80) {
            if (size - in < 2)
                break;
            literal = command & 3;
            distance = ((size_t)(command & 0x60) << 3) + source[in + 1] + 1;
            count = ((command & 0x1c) >> 2) + 3;
            in += 2;
        } else if (command < 0xc0) {
            if (size - in < 3)
                break;
            literal = source[in + 1] >> 6;
            distance = ((size_t)(source[in + 1] & 0x3f) << 8) + source[in + 2] + 1;
            count = (command & 0x3f) + 4;
            in += 3;
        } else if (command < 0xe0) {
            if (size - in < 4)
                break;
            literal = command & 3;
            distance = ((size_t)(command & 0x10) << 12) + ((size_t)source[in + 1] << 8) +
                source[in + 2] + 1;
            count = ((size_t)(command & 0x0c) << 6) + source[in + 3] + 5;
            in += 4;
        } else {
            literal = command < 0xfc ? ((size_t)(command & 0x1f) << 2) + 4 : command & 3;
            count = 0;
            distance = 0;
            in++;
        }
        if (literal > size - in || literal > capacity - out ||
            (count != 0 && (distance > out + literal || count > capacity - out - literal)))
            return SDL_SetError("Damaged 3DO movie record");
        memcpy(output + out, source + in, literal);
        in += literal;
        out += literal;
        for (; count > 0; count--, out++)
            output[out] = output[out - distance];
        if (command >= 0xfc)
            break;
    }
    if (out != capacity)
        return SDL_SetError("Truncated 3DO movie record");
    return 0;
}

/* A movie: a 40-byte header (record count at 4, height and width at 8 and
 * 12), then 24-byte records: offset, packed and unpacked sizes, a frame's
 * duration in 240ths of a second, and 1 for audio. Every record is RefPack.
 * Audio is signed 16-bit big-endian mono, the Mac's 11127 Hz; a frame is a
 * packed 16-bit cel drawn over the last one. The caller closes a failed movie. */
int SwcOpen3doMovie(const char *path, SwcMovie *movie)
{
    const uint8_t *record;
    uint32_t count;
    uint32_t index;
    uint32_t unpacked;
    size_t audioSize = 0;

    memset(movie, 0, sizeof(*movie));
    movie->file.data = SDL_LoadFile(path, &movie->file.size);
    if (movie->file.data == NULL)
        return -1;
    if (movie->file.size < 40 || SwcBE32(movie->file.data + 8) != SWC_FRAME_HEIGHT ||
        SwcBE32(movie->file.data + 12) != SWC_FRAME_WIDTH ||
        (count = SwcBE32(movie->file.data + 4)) == 0 || count > (movie->file.size - 40) / 24) {
        SDL_SetError("Invalid 3DO movie: %s", path);
        return -1;
    }
    movie->records = SDL_calloc(count, sizeof(*movie->records));
    movie->argb = SDL_calloc(SWC_FRAME_WIDTH * SWC_FRAME_HEIGHT, sizeof(*movie->argb));
    if (movie->records == NULL || movie->argb == NULL) {
        SDL_OutOfMemory();
        return -1;
    }
    for (index = 0; index < count; index++) {
        record = movie->file.data + 40 + (size_t)index * 24;
        if (SwcBE32(record) > movie->file.size || SwcBE32(record + 4) > movie->file.size -
            SwcBE32(record)) {
            SDL_SetError("3DO movie record %u is outside %s", index, path);
            return -1;
        }
        if (SwcBE32(record + 16) == 1) {
            audioSize += SwcBE32(record + 8);
        } else if (SwcBE32(record + 12) != 0) {
            movie->records[movie->recordCount++] = (SwcMovieRecord){SwcBE32(record + 12),
                SwcBE32(record + 4), SwcBE32(record)};
            if (movie->frameDuration == 0)
                movie->frameDuration = SwcBE32(record + 12);
        }
    }
    if (movie->recordCount == 0 || audioSize > 64 * 1024 * 1024) {
        SDL_SetError("Unsupported 3DO movie: %s", path);
        return -1;
    }
    movie->frameCount = movie->recordCount;
    movie->framesPerSecond = 240;
    movie->width = SWC_FRAME_WIDTH;
    movie->height = SWC_FRAME_HEIGHT;
    movie->sampleRate = 11127;
    movie->audioFormat = AUDIO_S16MSB;
    if (audioSize != 0) {
        movie->audio.data = SDL_malloc(audioSize);
        if (movie->audio.data == NULL) {
            SDL_OutOfMemory();
            return -1;
        }
        for (index = 0; index < count; index++) {
            record = movie->file.data + 40 + (size_t)index * 24;
            if (SwcBE32(record + 16) != 1)
                continue;
            unpacked = SwcBE32(record + 8);
            if (SwcUnpackRefPack(movie->file.data + SwcBE32(record), SwcBE32(record + 4),
                                 movie->audio.data + movie->audio.size, unpacked) != 0)
                return -1;
            movie->audio.size += unpacked;
        }
        movie->audio.size &= ~(size_t)1;
    }
    return 0;
}

/* Draws the next frame over the last: transparent runs and pixels keep its
 * pixels. */
int SwcNext3doMovieFrame(SwcMovie *movie)
{
    static const Swc3doCel cel = {SWC_CCB_PACKED, 0x1f001f00, 0, 16, {0}};
    const SwcMovieRecord *record;
    uint8_t *celData;
    uint8_t *frame;
    size_t unpacked;
    size_t index;
    uint32_t pixel;

    if (movie->nextRecord >= movie->recordCount)
        return 0;
    record = &movie->records[movie->nextRecord++];
    if (record->size < 5)
        return SDL_SetError("Damaged 3DO movie frame");
    unpacked = (size_t)movie->file.data[record->offset + 2] << 16 |
        (size_t)movie->file.data[record->offset + 3] << 8 | movie->file.data[record->offset + 4];
    if ((movie->file.data[record->offset] & 1) != 0 && record->size >= 8)
        unpacked = (size_t)movie->file.data[record->offset + 5] << 16 |
            (size_t)movie->file.data[record->offset + 6] << 8 | movie->file.data[record->offset + 7];
    if (unpacked > 4 * SWC_FRAME_WIDTH * SWC_FRAME_HEIGHT)
        return SDL_SetError("Oversized 3DO movie frame");
    celData = SDL_malloc(unpacked != 0 ? unpacked : 1);
    frame = SDL_malloc(SWC_FRAME_WIDTH * SWC_FRAME_HEIGHT * 4);
    if (celData == NULL || frame == NULL) {
        SDL_free(celData);
        SDL_free(frame);
        return SDL_OutOfMemory();
    }
    if (SwcUnpackRefPack(movie->file.data + record->offset, record->size, celData, unpacked) != 0) {
        movie->damagedFrames++;
    } else {
        SwcDecode3doFrame(&cel, celData, unpacked, SWC_FRAME_WIDTH, SWC_FRAME_HEIGHT, frame);
        for (index = 0; index < SWC_FRAME_WIDTH * SWC_FRAME_HEIGHT; index++) {
            pixel = (uint32_t)frame[index * 4] << 24 | (uint32_t)frame[index * 4 + 1] << 16 |
                    (uint32_t)frame[index * 4 + 2] << 8 | frame[index * 4 + 3];
            if (pixel != 0)
                movie->argb[index] = pixel;
        }
    }
    SDL_free(celData);
    SDL_free(frame);
    return 1;
}

/* COMM holds the rate as an 80-bit IEEE 754 extended value. */
static uint32_t SwcAiffRate16(const uint8_t extended[10])
{
    int exponent = ((extended[0] & 0x7f) << 8 | extended[1]) - 16383 - 63 + 16;
    uint64_t mantissa = 0;
    int index;

    for (index = 0; index < 8; index++)
        mantissa = mantissa << 8 | extended[2 + index];
    if ((extended[0] & 0x80) != 0 || exponent >= 0 || exponent < -63)
        return 0;
    return (uint32_t)((mantissa + (UINT64_C(1) << (-exponent - 1))) >> -exponent);
}

/* Mono 16-bit AIFF, or AIFC whose SDX2 bytes each replace (even) or add to
 * (odd) the last sample a doubled signed square. INST's sustain loop runs
 * between two MARK positions. */
int SwcRead3doSound(const uint8_t *data, size_t size, SwcSound *sound)
{
    const uint8_t *comm = NULL;
    const uint8_t *ssnd = NULL;
    const uint8_t *mark = NULL;
    const uint8_t *inst = NULL;
    uint32_t commSize = 0;
    uint32_t ssndSize = 0;
    uint32_t markSize = 0;
    uint32_t chunkSize;
    uint32_t frames;
    uint32_t offset;
    uint32_t loop[2] = {0, 0};
    unsigned int markers;
    unsigned int marker;
    unsigned int found = 0;
    size_t cursor;
    int16_t *samples;
    int sdx2 = 0;
    int value = 0;
    int delta;
    uint32_t index;

    memset(sound, 0, sizeof(*sound));
    if (size < 12 || memcmp(data, "FORM", 4) != 0 ||
        (memcmp(data + 8, "AIFF", 4) != 0 && memcmp(data + 8, "AIFC", 4) != 0))
        return SDL_SetError("Invalid 3DO sound");
    for (cursor = 12; size - cursor >= 8; cursor += 8 + (size_t)chunkSize + (chunkSize & 1)) {
        chunkSize = SwcBE32(data + cursor + 4);
        if (chunkSize > size - cursor - 8)
            return SDL_SetError("Truncated 3DO sound");
        if (memcmp(data + cursor, "COMM", 4) == 0) {
            comm = data + cursor + 8;
            commSize = chunkSize;
        } else if (memcmp(data + cursor, "SSND", 4) == 0) {
            ssnd = data + cursor + 8;
            ssndSize = chunkSize;
        } else if (memcmp(data + cursor, "MARK", 4) == 0) {
            mark = data + cursor + 8;
            markSize = chunkSize;
        } else if (memcmp(data + cursor, "INST", 4) == 0 && chunkSize >= 20) {
            inst = data + cursor + 8;
        }
        if (size - cursor - 8 - chunkSize < (chunkSize & 1))
            break;
    }
    if (comm == NULL || commSize < 18 || ssnd == NULL || ssndSize < 8 ||
        comm[0] != 0 || comm[1] != 1 || comm[6] != 0 || comm[7] != 16)
        return SDL_SetError("Unsupported 3DO sound format");
    if (memcmp(data + 8, "AIFC", 4) == 0) {
        if (commSize < 22 || (memcmp(comm + 18, "SDX2", 4) != 0 &&
                              memcmp(comm + 18, "NONE", 4) != 0))
            return SDL_SetError("Unsupported 3DO sound compression");
        sdx2 = memcmp(comm + 18, "SDX2", 4) == 0;
    }
    frames = SwcBE32(comm + 2);
    sound->rate = SwcAiffRate16(comm + 8);
    offset = SwcBE32(ssnd);
    if (sound->rate < (4000U << 16) || sound->rate > (48000U << 16) || frames == 0 ||
        offset > ssndSize - 8 || frames > (ssndSize - 8 - offset) / (sdx2 ? 1 : 2) ||
        frames > 16 * 1024 * 1024)
        return SDL_SetError("Invalid 3DO sound data");
    samples = SDL_malloc((size_t)frames * 2);
    if (samples == NULL)
        return SDL_OutOfMemory();
    for (index = 0; index < frames; index++) {
        if (sdx2) {
            delta = (int8_t)ssnd[8 + offset + index];
            if ((delta & 1) == 0)
                value = 0;
            value = SDL_clamp(value + delta * SDL_abs(delta) * 2, -32768, 32767);
        } else {
            value = (int16_t)(ssnd[8 + offset + index * 2] << 8 | ssnd[9 + offset + index * 2]);
        }
        samples[index] = (int16_t)value;
    }
    sound->samples.data = (uint8_t *)samples;
    sound->samples.size = (size_t)frames * 2;
    sound->bits = 16;
    sound->baseNote = inst != NULL ? (int8_t)inst[0] : 60;
    /* INST +8: the sustain loop's play mode, then its two marker IDs. */
    if (inst != NULL && mark != NULL && markSize >= 2 && (inst[8] != 0 || inst[9] != 0)) {
        markers = (unsigned int)(mark[0] << 8 | mark[1]);
        for (cursor = 2, marker = 0; marker < markers && markSize - cursor >= 7; marker++) {
            for (index = 0; index < 2; index++) {
                if (mark[cursor] == inst[10 + index * 2] && mark[cursor + 1] == inst[11 + index * 2]) {
                    loop[index] = SwcBE32(mark + cursor + 2);
                    found |= 1U << index;
                }
            }
            cursor += 7 + mark[cursor + 6] + ((mark[cursor + 6] + 1) & 1);
        }
        if (found == 3 && loop[0] < loop[1] && loop[1] <= frames) {
            sound->loopStart = loop[0];
            sound->loopEnd = loop[1];
        }
    }
    return 0;
}

/* The 3DO's text colours (a 32-entry table the cockpit and menus print
 * with): white for the Mac's white text, its yellow for the readouts'
 * values, its grey for disabled entries and black. */
void SwcGet3doUiColors(SDL_Color colors[256])
{
    int index;

    for (index = 0; index < 256; index++)
        colors[index] = (SDL_Color){255, 255, 255, 255};
    colors[0x84] = (SDL_Color){165, 189, 0, 255};
    colors[0xb0] = (SDL_Color){74, 74, 74, 255};
    colors[0xf9] = (SDL_Color){0, 0, 0, 255};
    colors[0xff] = (SDL_Color){0, 0, 0, 255};
}
