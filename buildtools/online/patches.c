/* Online play with the iOS release (1.3.5), for the Android 1.0.11 game code in boz.s3e.
 *
 * Both releases use the same servers and messages, but iOS was made IPv6-capable later, which
 * changed how it encodes peer addresses. The functions below replace or wrap functions of the game.
 *
 * build.sh compiles this file to patches.bin, which patch_boz.py puts into unused space of the game
 * code. There is no loader: the code must not use absolute addresses, writable data or a C library.
 * patches.ld has the addresses of the game_* symbols. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Addresses relative to the code instead of absolute ones. */
#pragma GCC visibility push(hidden)

/* Host address of a room: the private address, four unused ones, the public address and the NAT
 * type. Android stores {u32 ip, u16 port}, iOS {u8 is_ipv4, u8 ip[16], u16 port}. */
enum {
    HOST_ADDRESS_CAPACITY = 0xff,
    ANDROID_ADDRESS_SIZE = 6,
    ANDROID_PUBLIC_ADDRESS_OFFSET = 0x1e,
    ANDROID_NAT_TYPE_OFFSET = 0x24,
    ANDROID_HOST_ADDRESS_SIZE = 0x25,
    IOS_ADDRESS_PORT_OFFSET = 0x11,
    IOS_PUBLIC_ADDRESS_OFFSET = 0x5f,
    IOS_NAT_TYPE_OFFSET = 0x72,
    IOS_HOST_ADDRESS_SIZE = 0x73,

    /* Neither game reads this range. The Vita port repeats the private address there, in the
     * Android format, behind a marker. */
    CROSSPLAY_MARKER_OFFSET = 0x40,
    CROSSPLAY_PRIVATE_ADDRESS_OFFSET = 0x44,
};

enum {
    ENDPOINT_STUN = 1,
    ENDPOINT_IPV4 = 2,
    ENDPOINT_IPV4_WIRE_SIZE = 7,
    IOS_ENDPOINT_IPV4 = 3,

    VOICE_EVENT_HEADER_SIZE = 4,
    IOS_VOICE_ADDRESS_SIZE = 26,

    MAX_VECTOR_LENGTH = 0x400,
};

struct room {
    uint8_t unused0[0x0c];
    uint8_t host_address[HOST_ADDRESS_CAPACITY];
    uint8_t unused1;
    uint32_t host_address_size;
    uint8_t unused2[0x0c];
    uint32_t label;
    uint8_t unused3[0x40];
};

struct room_results {
    uint8_t unused0[0x1c];
    struct room *rooms;
    uint8_t unused1[4];
    uint32_t count;
};

struct list_rooms_command {
    uint8_t unused0[0x3c];
    struct room_results *results;
    uint8_t unused1[8];
    const char *label;
};

struct network_buffer {
    void *vtable;
    uint32_t readable;
    uint32_t capacity;
    uint32_t writable;
    uint8_t *base;
    uint32_t owns_base;
    uint8_t *read_cursor;
    uint8_t *write_cursor;
    uint8_t is_writing;
};

struct endpoint {
    uint8_t addresses[0x104];
    uint32_t type;
};

struct voice_event {
    void *vtable;
    uint32_t id;
    uint8_t unused0[8];
    uint8_t header[VOICE_EVENT_HEADER_SIZE];
};

struct property {
    uint8_t unused0[8];
    const char *name;
    uint8_t unused1[0x0c];
    uint32_t count;
};

_Static_assert(sizeof(void *) == 4, "32-bit game");
_Static_assert(offsetof(struct room, host_address_size) == 0x10c, "room address size");
_Static_assert(offsetof(struct room, label) == 0x11c, "room label");
_Static_assert(sizeof(struct room) == 0x160, "room size");
_Static_assert(offsetof(struct room_results, count) == 0x24, "room count");
_Static_assert(offsetof(struct list_rooms_command, label) == 0x48, "searched label");
_Static_assert(offsetof(struct network_buffer, is_writing) == 0x20, "network buffer direction");
_Static_assert(sizeof(struct endpoint) == 0x108, "endpoint size");
_Static_assert(offsetof(struct voice_event, header) == 0x10, "voice event header");
_Static_assert(offsetof(struct property, count) == 0x18, "property count");

/* Null unless the game is connected to the online server. */
extern void *game_demonware_connection;

int32_t game_serialize_common_address(void *common_address, uint8_t *output);
int32_t game_read_endpoint(struct network_buffer *buffer, struct endpoint *endpoint);
int32_t game_write_endpoint(struct network_buffer *buffer, struct endpoint *endpoint);
int32_t game_read_buffer(struct network_buffer *buffer, void *output, uint32_t size);
int32_t game_deserialize_room(struct room *room, void *reader);
int32_t game_rooms_listed(struct list_rooms_command *command);
int32_t game_serialize_voice_event(struct voice_event *event, struct network_buffer *buffer);
int32_t game_read_uint_vector(const struct property *property, void *vectors,
                              struct network_buffer *buffer);
int32_t game_read_bool_vector(const struct property *property, void *vectors,
                              struct network_buffer *buffer);

/* Entry points. patch_boz.py uses their order. */
__asm__(".section .entry, \"ax\", %progbits\n"
        ".syntax unified\n"
        ".thumb\n"
        "b.w set_host_address\n"
        "b.w serialize_endpoint\n"
        "b.w deserialize_room\n"
        "b.w rooms_listed\n"
        "b.w serialize_voice_event\n"
        "b.w read_uint_vector\n"
        "b.w read_bool_vector\n"
        ".text\n");

static const uint8_t crossplay_marker[] = {'B', 'Z', 'V', '1'};

static void copy(uint8_t *output, const uint8_t *input, uint32_t size) {
    while (size--) {
        *output++ = *input++;
    }
}

static void clear(uint8_t *output, uint32_t size) {
    while (size--) {
        *output++ = 0;
    }
}

static bool equal(const uint8_t *a, const uint8_t *b, uint32_t size) {
    while (size--) {
        if (*a++ != *b++) {
            return false;
        }
    }
    return true;
}

static bool is_zero(const uint8_t *data, uint32_t size) {
    while (size--) {
        if (*data++) {
            return false;
        }
    }
    return true;
}

static bool same_text(const char *a, const char *b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static uint32_t read_u32(const uint8_t *data) {
    return data[0] | data[1] << 8 | data[2] << 16 | (uint32_t)data[3] << 24;
}

/* Local Wi-Fi uses the same code without a Demonware connection. */
static bool playing_online(void) {
    return game_demonware_connection != NULL;
}

static void write_ios_address(uint8_t *output, const uint8_t *android_address) {
    clear(output, IOS_ADDRESS_PORT_OFFSET);
    output[0] = 1;
    copy(output + 1, android_address, 4);
    copy(output + IOS_ADDRESS_PORT_OFFSET, android_address + 4, 2);
}

/* The game cannot use IPv6 addresses. They stay zero. */
static void read_ios_address(uint8_t *android_address, const uint8_t *ios_address) {
    if (ios_address[0] == 1) {
        copy(android_address, ios_address + 1, 4);
    }
    copy(android_address + 4, ios_address + IOS_ADDRESS_PORT_OFFSET, 2);
}

/* Replaces bdMatchMakingInfo::setHostAddr. Both games read fixed offsets and ignore the size, so
 * one message can hold the public address in both formats. Only the private address overlaps. It
 * keeps the Android format, which the server at boz-online.xubi.org converts for iOS guests. */
void set_host_address(struct room *room, void *const *common_address) {
    uint8_t *output = room->host_address;
    clear(output, HOST_ADDRESS_CAPACITY);
    room->host_address_size = 0;
    if (!*common_address) {
        return;
    }

    uint8_t android[ANDROID_HOST_ADDRESS_SIZE];
    clear(android, sizeof(android));
    game_serialize_common_address(*common_address, android);

    copy(output, android, sizeof(android));
    copy(output + CROSSPLAY_MARKER_OFFSET, crossplay_marker, sizeof(crossplay_marker));
    copy(output + CROSSPLAY_PRIVATE_ADDRESS_OFFSET, android, ANDROID_ADDRESS_SIZE);
    write_ios_address(output + IOS_PUBLIC_ADDRESS_OFFSET, android + ANDROID_PUBLIC_ADDRESS_OFFSET);
    output[IOS_NAT_TYPE_OFFSET] = android[ANDROID_NAT_TYPE_OFFSET];
    room->host_address_size = IOS_HOST_ADDRESS_SIZE;
}

int32_t deserialize_room(struct room *room, void *reader) {
    int32_t result = game_deserialize_room(room, reader);
    if (!result || room->host_address_size != IOS_HOST_ADDRESS_SIZE) {
        return result;
    }

    uint8_t *address = room->host_address;
    uint8_t android[ANDROID_HOST_ADDRESS_SIZE];
    clear(android, sizeof(android));
    if (equal(address + CROSSPLAY_MARKER_OFFSET, crossplay_marker, sizeof(crossplay_marker))) {
        copy(android, address + CROSSPLAY_PRIVATE_ADDRESS_OFFSET, ANDROID_ADDRESS_SIZE);
    } else {
        read_ios_address(android, address);
    }
    read_ios_address(android + ANDROID_PUBLIC_ADDRESS_OFFSET, address + IOS_PUBLIC_ADDRESS_OFFSET);
    android[ANDROID_NAT_TYPE_OFFSET] = address[IOS_NAT_TYPE_OFFSET];

    clear(address, HOST_ADDRESS_CAPACITY);
    copy(address, android, sizeof(android));
    room->host_address_size = sizeof(android);
    return result;
}

/* A room's label is the hash of its map name, with "s_" in front once the match has started. */
static bool has_map(uint32_t label) {
    static const uint32_t labels[] = {
        0x7c998956, 0x1b13d6c8, /* kino */
        0xef3be7a8, 0x511a6c5a, /* ascension */
        0x220c2a65, 0xa421b817, /* callofthedead */
        0x082c6625, 0xf6de1657, /* deadops */
        0xe7f7ff9f, 0x49d68451, /* vote_room */
        0x00001505, 0x00597977, /* empty: a guest of a map vote took over the room */
    };
    for (uint32_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        if (label == labels[i]) {
            return true;
        }
    }
    return false;
}

/* A map vote searches for an empty label and finds rooms with any map, including those that only
 * modified releases have. The game would join such a room and then fail to load its map. A search
 * for one map only finds that map, so leave its results alone. */
int32_t rooms_listed(struct list_rooms_command *command) {
    if (!command->label || command->label[0] != '\0') {
        return game_rooms_listed(command);
    }

    struct room_results *results = command->results;
    const uint32_t total = results->count;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < total; ++i) {
        if (!has_map(results->rooms[i].label)) {
            continue;
        }
        if (kept != i) {
            copy((uint8_t *)&results->rooms[kept], (const uint8_t *)&results->rooms[i],
                 sizeof(struct room));
        }
        ++kept;
    }

    results->count = kept;
    int32_t result = game_rooms_listed(command);
    results->count = total;
    return result;
}

/* Replaces the function that picks the reader or the writer. Type 2 means IPv6 on iOS, where IPv4
 * is type 3. Every release reads the STUN pair the same way, so send a single address as both
 * halves of a pair. */
int32_t serialize_endpoint(struct network_buffer *buffer, struct endpoint *endpoint) {
    if (buffer->is_writing) {
        if (endpoint->type != ENDPOINT_IPV4 || !playing_online()) {
            return game_write_endpoint(buffer, endpoint);
        }
        struct endpoint pair;
        clear((uint8_t *)&pair, sizeof(pair));
        pair.type = ENDPOINT_STUN;
        copy(pair.addresses, endpoint->addresses, ANDROID_ADDRESS_SIZE);
        copy(pair.addresses + 8, endpoint->addresses, ANDROID_ADDRESS_SIZE);
        return game_write_endpoint(buffer, &pair);
    }

    if (buffer->readable >= ENDPOINT_IPV4_WIRE_SIZE && playing_online() &&
        *buffer->read_cursor == IOS_ENDPOINT_IPV4) {
        *buffer->read_cursor = ENDPOINT_IPV4;
    }
    return game_read_endpoint(buffer, endpoint);
}

/* {u8 is_ipv6, u8 unused[3], u8 ipv4[4], u8 ipv6[16], u16 port} */
static bool is_ios_voice_address(const uint8_t *address) {
    if (address[0] == 0) {
        return is_zero(address + 8, 16);
    }
    return address[0] == 1 && is_zero(address + 4, 4);
}

/* iOS sends two 26-byte voice addresses instead of 12 bytes. Read as Android's, they turn into an
 * unrelated address, which the game then contacts on every frame. Skip the message and clear its
 * ID, so that nothing handles it. Voice chat with iOS is not supported. */
int32_t serialize_voice_event(struct voice_event *event, struct network_buffer *buffer) {
    uint8_t ios_event[VOICE_EVENT_HEADER_SIZE + 2 * IOS_VOICE_ADDRESS_SIZE];
    if (!buffer->is_writing && buffer->readable >= sizeof(ios_event)) {
        const uint8_t *addresses = buffer->read_cursor + VOICE_EVENT_HEADER_SIZE;
        if (is_ios_voice_address(addresses) &&
            is_ios_voice_address(addresses + IOS_VOICE_ADDRESS_SIZE)) {
            int32_t result = game_read_buffer(buffer, ios_event, sizeof(ios_event));
            copy(event->header, ios_event, sizeof(event->header));
            event->id = 0;
            return result;
        }
    }
    return game_serialize_voice_event(event, buffer);
}

/* 64-bit iOS writes the length of a replicated vector as eight bytes, but every release reads four.
 * Remove the other four only when the size of the message proves that they are there. */
static void remove_ios_length_padding(const struct property *property,
                                      struct network_buffer *buffer, uint32_t element_size) {
    if (buffer->is_writing || property->count != 1 || buffer->readable < 8) {
        return;
    }

    uint8_t *data = buffer->read_cursor;
    const uint32_t length = read_u32(data);
    if (length > MAX_VECTOR_LENGTH || !is_zero(data + 4, 4)) {
        return;
    }

    /* Size of the properties that follow in the same message. */
    uint32_t trailing_size;
    if (same_text(property->name, "entsList") ||
        same_text(property->name, "m_ActiveShieldSegments")) {
        trailing_size = 0;
    } else if (same_text(property->name, "playerNamedHashes")) {
        trailing_size = 5;
    } else {
        return;
    }

    if (buffer->readable == 8 + length * element_size + trailing_size) {
        copy(data + 4, data, 4);
        buffer->read_cursor += 4;
        buffer->readable -= 4;
        buffer->writable += 4;
    }
}

int32_t read_uint_vector(const struct property *property, void *vectors,
                         struct network_buffer *buffer) {
    remove_ios_length_padding(property, buffer, 4);
    return game_read_uint_vector(property, vectors, buffer);
}

int32_t read_bool_vector(const struct property *property, void *vectors,
                         struct network_buffer *buffer) {
    remove_ios_length_padding(property, buffer, 1);
    return game_read_bool_vector(property, vectors, buffer);
}
