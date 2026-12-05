/* Wire protocol header coding: see protocol.h for the frame layout. */

#include "protocol.h"

void sfemu_proto_encode_u32(uint8_t *out, uint32_t value) {
  out[0] = (uint8_t)(value & 0xffu);
  out[1] = (uint8_t)((value >> 8) & 0xffu);
  out[2] = (uint8_t)((value >> 16) & 0xffu);
  out[3] = (uint8_t)((value >> 24) & 0xffu);
}

uint32_t sfemu_proto_decode_u32(const uint8_t *in) {
  return (uint32_t)in[0] | ((uint32_t)in[1] << 8) | ((uint32_t)in[2] << 16) |
         ((uint32_t)in[3] << 24);
}

void sfemu_proto_encode_u64(uint8_t *out, uint64_t value) {
  for (int i = 0; i < 8; i++) {
    out[i] = (uint8_t)((value >> (8 * i)) & 0xffu);
  }
}

uint64_t sfemu_proto_decode_u64(const uint8_t *in) {
  uint64_t value = 0;
  for (int i = 0; i < 8; i++) {
    value |= (uint64_t)in[i] << (8 * i);
  }
  return value;
}

void sfemu_proto_encode_header(uint8_t *out, uint32_t type, uint32_t payload_size,
                               int64_t time_ns) {
  sfemu_proto_encode_u32(out, type);
  sfemu_proto_encode_u32(out + 4, payload_size);
  sfemu_proto_encode_u64(out + 8, (uint64_t)time_ns);
}

int sfemu_proto_decode_header(const uint8_t *in, uint32_t *type, uint32_t *payload_size,
                              int64_t *time_ns) {
  *type = sfemu_proto_decode_u32(in);
  *payload_size = sfemu_proto_decode_u32(in + 4);
  if (*payload_size > SFEMU_PROTOCOL_MAX_PAYLOAD) {
    return -1;
  }
  *time_ns = (int64_t)sfemu_proto_decode_u64(in + 8);
  return 0;
}
