#pragma once
// The key of the handshake is not checked here.
struct base64_encodestate {};
inline void base64_init_encodestate(base64_encodestate *) {}
inline int base64_encode_block(const char *, int, char *out, base64_encodestate *) { *out = 'k'; return 1; }
inline int base64_encode_blockend(char *out, base64_encodestate *) { *out = 0; return 0; }
