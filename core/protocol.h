/* Hub-to-client wire protocol.
 *
 * Every message is a 12-byte header followed by payload bytes:
 *
 *     bytes 0..3   type (little-endian uint32)
 *     bytes 4..7   payload length (little-endian uint32)
 *     bytes 8..15  time (little-endian uint64, signed nanoseconds)
 *
 * The time field means the client's local time in messages the client sends,
 * and the global deadline in messages the hub sends. Everything travels over
 * the hub-side socketpair end the child inherited at fd SFEMU_HUB_FD; the
 * socket survives the client's re-exec reset because its descriptor is
 * inherited across exec.
 *
 * Messages are one-directional commands or reports; the exchange itself stays
 * in lockstep - a module sends reports only after being granted an advance -
 * which keeps arrival ordering deterministic without extra framing (ADR 0001,
 * sections 2 and 3).
 */

#ifndef SFEMU_PROTOCOL_H
#define SFEMU_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

/* The descriptor a spawned module process finds its hub socket at. */
#define SFEMU_HUB_FD 3

/* Largest payload the protocol carries; bus-byte bursts batch above this
 * level in the bus model instead (P4). */
#define SFEMU_PROTOCOL_MAX_PAYLOAD 1024

/** Message type tags. */
typedef enum {
  /* Client to hub: announces (re)boot. Payload: 16-byte zero-padded uid. */
  SFEMU_MSG_GREET = 1,
  /* Hub to client: local time may run to the header time. No payload. */
  SFEMU_MSG_ADVANCE = 2,
  /* Client to hub: something happened at the header's local time.
   * Payload: opaque bytes (bus byte, pin edge, model tick detail). */
  SFEMU_MSG_EVENT = 3,
  /* Hub to client: re-exec yourself now. No payload. */
  SFEMU_MSG_RESET = 4,
  /* Hub to client: exit cleanly. No payload. */
  SFEMU_MSG_SHUTDOWN = 5,
} sfemu_msg_type;

#define SFEMU_PROTOCOL_HEADER_SIZE 16
/* GREET payload: a fixed 16-byte zero-padded identity. */
#define SFEMU_PROTOCOL_UID_SIZE 16

/* Encode/decode the fixed header (native struct layout is not wire-stable,
 * so fields move byte by byte through little-endian order). */
void sfemu_proto_encode_header(uint8_t *out, uint32_t type, uint32_t payload_size, int64_t time_ns);

/* Returns 0 and fills the three outputs when the header decodes cleanly. */
int sfemu_proto_decode_header(const uint8_t *in, uint32_t *type, uint32_t *payload_size,
                              int64_t *time_ns);

void sfemu_proto_encode_u32(uint8_t *out, uint32_t value);
uint32_t sfemu_proto_decode_u32(const uint8_t *in);
void sfemu_proto_encode_u64(uint8_t *out, uint64_t value);
uint64_t sfemu_proto_decode_u64(const uint8_t *in);

#endif /* SFEMU_PROTOCOL_H */
