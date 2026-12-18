/*
 * Copyright (C) 2026 Balint Fodor (@github.com/bbfodor)
 *
 * This library is free software, thus it can be redistributed
 * and/or modified under the terms of the GNU LGPL-2.1 license.
 * 
 * This library is distributed WITHOUT ANY WARRANTY.
 * 
 * As a special exception, you may statically link this library into
 * your proprietary application without the obligation to provide
 * object files or allow relinking.
*/

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/*
NB -> bytes per block
BL -> block length
NK -> bytes per key
NR -> round times
KL -> key length
*/
#define NB 4
#define BL 16
#if !defined(AES_128) && !defined(AES_192) && !defined(AES_256)
    #define AES_128
#endif
#ifdef AES_128
    #define NK 4
    #define NR 10
    #define KL 16
#endif
#ifdef AES_192
	#define NK 6
	#define NR 12
	#define KL 24
#endif
#ifdef AES_256
    #define NK 8
    #define NR 14
    #define KL 32
#endif

#define XTM(x) (xbox[(x)])
#define GF128_R 0xe1
#define BIT_AT(X, i) ((X)[(i) / 8] & (1 << (7 - i % 8)))

typedef uint8_t aes_block[BL];
typedef uint8_t aes_key[KL];
typedef uint8_t aes_state[4][4];

typedef struct {
    uint8_t b0;
    uint8_t b1;
    uint8_t b2;
    uint8_t b3;
} aes_word;
typedef struct {
    aes_word round_keys[NB * (NR + 1)];
    aes_block J0;
    aes_block H;
} aes_gcm_ctx;

static const uint8_t rcon[11] = {
  0x8d, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36
};
static const uint8_t sbox[256] = {
	0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
	0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
	0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
	0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
	0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
	0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
	0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
	0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
	0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
	0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
	0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
	0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
	0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
	0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
	0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
	0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16
};
static const uint8_t sbox_inv[256] = {
	0x52, 0x09, 0x6a, 0xd5, 0x30, 0x36, 0xa5, 0x38, 0xbf, 0x40, 0xa3, 0x9e, 0x81, 0xf3, 0xd7, 0xfb,
	0x7c, 0xe3, 0x39, 0x82, 0x9b, 0x2f, 0xff, 0x87, 0x34, 0x8e, 0x43, 0x44, 0xc4, 0xde, 0xe9, 0xcb,
	0x54, 0x7b, 0x94, 0x32, 0xa6, 0xc2, 0x23, 0x3d, 0xee, 0x4c, 0x95, 0x0b, 0x42, 0xfa, 0xc3, 0x4e,
	0x08, 0x2e, 0xa1, 0x66, 0x28, 0xd9, 0x24, 0xb2, 0x76, 0x5b, 0xa2, 0x49, 0x6d, 0x8b, 0xd1, 0x25,
	0x72, 0xf8, 0xf6, 0x64, 0x86, 0x68, 0x98, 0x16, 0xd4, 0xa4, 0x5c, 0xcc, 0x5d, 0x65, 0xb6, 0x92,
	0x6c, 0x70, 0x48, 0x50, 0xfd, 0xed, 0xb9, 0xda, 0x5e, 0x15, 0x46, 0x57, 0xa7, 0x8d, 0x9d, 0x84,
	0x90, 0xd8, 0xab, 0x00, 0x8c, 0xbc, 0xd3, 0x0a, 0xf7, 0xe4, 0x58, 0x05, 0xb8, 0xb3, 0x45, 0x06,
	0xd0, 0x2c, 0x1e, 0x8f, 0xca, 0x3f, 0x0f, 0x02, 0xc1, 0xaf, 0xbd, 0x03, 0x01, 0x13, 0x8a, 0x6b,
	0x3a, 0x91, 0x11, 0x41, 0x4f, 0x67, 0xdc, 0xea, 0x97, 0xf2, 0xcf, 0xce, 0xf0, 0xb4, 0xe6, 0x73,
	0x96, 0xac, 0x74, 0x22, 0xe7, 0xad, 0x35, 0x85, 0xe2, 0xf9, 0x37, 0xe8, 0x1c, 0x75, 0xdf, 0x6e,
	0x47, 0xf1, 0x1a, 0x71, 0x1d, 0x29, 0xc5, 0x89, 0x6f, 0xb7, 0x62, 0x0e, 0xaa, 0x18, 0xbe, 0x1b,
	0xfc, 0x56, 0x3e, 0x4b, 0xc6, 0xd2, 0x79, 0x20, 0x9a, 0xdb, 0xc0, 0xfe, 0x78, 0xcd, 0x5a, 0xf4,
	0x1f, 0xdd, 0xa8, 0x33, 0x88, 0x07, 0xc7, 0x31, 0xb1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xec, 0x5f,
	0x60, 0x51, 0x7f, 0xa9, 0x19, 0xb5, 0x4a, 0x0d, 0x2d, 0xe5, 0x7a, 0x9f, 0x93, 0xc9, 0x9c, 0xef,
	0xa0, 0xe0, 0x3b, 0x4d, 0xae, 0x2a, 0xf5, 0xb0, 0xc8, 0xeb, 0xbb, 0x3c, 0x83, 0x53, 0x99, 0x61,
	0x17, 0x2b, 0x04, 0x7e, 0xba, 0x77, 0xd6, 0x26, 0xe1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0c, 0x7d
};
static const uint8_t xbox[256] = {
	0x00, 0x02, 0x04, 0x06, 0x08, 0x0a, 0x0c, 0x0e, 0x10, 0x12, 0x14, 0x16, 0x18, 0x1a, 0x1c, 0x1e,
	0x20, 0x22, 0x24, 0x26, 0x28, 0x2a, 0x2c, 0x2e, 0x30, 0x32, 0x34, 0x36, 0x38, 0x3a, 0x3c, 0x3e,
	0x40, 0x42, 0x44, 0x46, 0x48, 0x4a, 0x4c, 0x4e, 0x50, 0x52, 0x54, 0x56, 0x58, 0x5a, 0x5c, 0x5e,
	0x60, 0x62, 0x64, 0x66, 0x68, 0x6a, 0x6c, 0x6e, 0x70, 0x72, 0x74, 0x76, 0x78, 0x7a, 0x7c, 0x7e,
	0x80, 0x82, 0x84, 0x86, 0x88, 0x8a, 0x8c, 0x8e, 0x90, 0x92, 0x94, 0x96, 0x98, 0x9a, 0x9c, 0x9e,
	0xa0, 0xa2, 0xa4, 0xa6, 0xa8, 0xaa, 0xac, 0xae, 0xb0, 0xb2, 0xb4, 0xb6, 0xb8, 0xba, 0xbc, 0xbe,
	0xc0, 0xc2, 0xc4, 0xc6, 0xc8, 0xca, 0xcc, 0xce, 0xd0, 0xd2, 0xd4, 0xd6, 0xd8, 0xda, 0xdc, 0xde,
	0xe0, 0xe2, 0xe4, 0xe6, 0xe8, 0xea, 0xec, 0xee, 0xf0, 0xf2, 0xf4, 0xf6, 0xf8, 0xfa, 0xfc, 0xfe,
	0x1b, 0x19, 0x1f, 0x1d, 0x13, 0x11, 0x17, 0x15, 0x0b, 0x09, 0x0f, 0x0d, 0x03, 0x01, 0x07, 0x05,
	0x3b, 0x39, 0x3f, 0x3d, 0x33, 0x31, 0x37, 0x35, 0x2b, 0x29, 0x2f, 0x2d, 0x23, 0x21, 0x27, 0x25,
	0x5b, 0x59, 0x5f, 0x5d, 0x53, 0x51, 0x57, 0x55, 0x4b, 0x49, 0x4f, 0x4d, 0x43, 0x41, 0x47, 0x45,
	0x7b, 0x79, 0x7f, 0x7d, 0x73, 0x71, 0x77, 0x75, 0x6b, 0x69, 0x6f, 0x6d, 0x63, 0x61, 0x67, 0x65,
	0x9b, 0x99, 0x9f, 0x9d, 0x93, 0x91, 0x97, 0x95, 0x8b, 0x89, 0x8f, 0x8d, 0x83, 0x81, 0x87, 0x85,
	0xbb, 0xb9, 0xbf, 0xbd, 0xb3, 0xb1, 0xb7, 0xb5, 0xab, 0xa9, 0xaf, 0xad, 0xa3, 0xa1, 0xa7, 0xa5,
	0xdb, 0xd9, 0xdf, 0xdd, 0xd3, 0xd1, 0xd7, 0xd5, 0xcb, 0xc9, 0xcf, 0xcd, 0xc3, 0xc1, 0xc7, 0xc5,
	0xfb, 0xf9, 0xff, 0xfd, 0xf3, 0xf1, 0xf7, 0xf5, 0xeb, 0xe9, 0xef, 0xed, 0xe3, 0xe1, 0xe7, 0xe5,
};

/* AES core */

static void key_expand(const uint8_t aes_key[4 * NK], aes_word rk[NB * (NR + 1)]) {
	aes_word temp;
	int i = 0;

	while (i < NK) {
		rk[i].b0 = aes_key[4 * i    ];
		rk[i].b1 = aes_key[4 * i + 1];
		rk[i].b2 = aes_key[4 * i + 2];
		rk[i].b3 = aes_key[4 * i + 3];
		i++;
	}

	i = NK;
	while (i < NB * (NR + 1)) {
		temp = rk[i - 1];
		if (i % NK == 0) {
			uint8_t temp_b = temp.b0;
			temp.b0 = sbox[temp.b1] ^ rcon[i / NK];
			temp.b1 = sbox[temp.b2];
			temp.b2 = sbox[temp.b3];
			temp.b3 = sbox[temp_b ];
		}
#ifdef AES_256
		else if ((i % NK) == 4) {
			temp.b0 = sbox[temp.b0];
			temp.b1 = sbox[temp.b1];
			temp.b2 = sbox[temp.b2];
			temp.b3 = sbox[temp.b3];
		}
#endif

		rk[i].b0 = rk[i - NK].b0 ^ temp.b0;
		rk[i].b1 = rk[i - NK].b1 ^ temp.b1;
		rk[i].b2 = rk[i - NK].b2 ^ temp.b2;
		rk[i].b3 = rk[i - NK].b3 ^ temp.b3;

		i++;
	}
}

static void add_round_key(unsigned int round, aes_state s, const aes_word w[NB * (NR + 1)]) {
	unsigned int r = 0;

	while (r < NB) {
		s[r][0] ^= w[round * NB + r].b0;
		s[r][1] ^= w[round * NB + r].b1;
		s[r][2] ^= w[round * NB + r].b2;
		s[r][3] ^= w[round * NB + r].b3;

		r++;
	}
}

static void sub_shift_rows(aes_state* s) {
	(*s)[0][0] = sbox[(*s)[0][0]];
	(*s)[1][0] = sbox[(*s)[1][0]];
	(*s)[2][0] = sbox[(*s)[2][0]];
	(*s)[3][0] = sbox[(*s)[3][0]];

	uint8_t temp = (*s)[0][1];
	(*s)[0][1] = sbox[(*s)[1][1]];
	(*s)[1][1] = sbox[(*s)[2][1]];
	(*s)[2][1] = sbox[(*s)[3][1]];
	(*s)[3][1] = sbox[temp];

	temp = (*s)[0][2];
	(*s)[0][2] = sbox[(*s)[2][2]];
	(*s)[2][2] = sbox[temp];

	temp = (*s)[1][2];
	(*s)[1][2] = sbox[(*s)[3][2]];
	(*s)[3][2] = sbox[temp];

	temp = (*s)[0][3];
	(*s)[0][3] = sbox[(*s)[3][3]];
	(*s)[3][3] = sbox[(*s)[2][3]];
	(*s)[2][3] = sbox[(*s)[1][3]];
	(*s)[1][3] = sbox[temp];
}

static inline void mix_columns(aes_state s) {
	int r;

	for (r = 0; r < NB; r++) {
		uint8_t temp = s[r][0];
		uint8_t allXOR = s[r][0] ^ s[r][1] ^ s[r][2] ^ s[r][3];

		s[r][0] = XTM(s[r][0] ^ s[r][1]) ^ allXOR ^ s[r][0];
		s[r][1] = XTM(s[r][1] ^ s[r][2]) ^ allXOR ^ s[r][1];
		s[r][2] = XTM(s[r][2] ^ s[r][3]) ^ allXOR ^ s[r][2];
		s[r][3] = XTM(s[r][3] ^ temp   ) ^ allXOR ^ s[r][3];
	}
}

static void aes_encrypt_block(aes_state* aes_state, const aes_word round_keys[NB * (NR + 1)]) {
	add_round_key(0, *aes_state, round_keys);

	unsigned int round=0;
	for (round = 1; round < NR; round++) {
		sub_shift_rows(aes_state);
		mix_columns(*aes_state);
		add_round_key(round, *aes_state, round_keys);
	}

	sub_shift_rows(aes_state);
	add_round_key(NR, *aes_state, round_keys);
}

/* Inverse */

static void sub_shift_rows_inv(aes_state* s) {
	(*s)[0][0] = sbox_inv[(*s)[0][0]];
	(*s)[1][0] = sbox_inv[(*s)[1][0]];
	(*s)[2][0] = sbox_inv[(*s)[2][0]];
	(*s)[3][0] = sbox_inv[(*s)[3][0]];

	uint8_t temp = (*s)[3][1];
	(*s)[3][1] = sbox_inv[(*s)[2][1]];
	(*s)[2][1] = sbox_inv[(*s)[1][1]];
	(*s)[1][1] = sbox_inv[(*s)[0][1]];
	(*s)[0][1] = sbox_inv[temp];

	temp = (*s)[0][2];
	(*s)[0][2] = sbox_inv[(*s)[2][2]];
	(*s)[2][2] = sbox_inv[temp];

	temp = (*s)[1][2];
	(*s)[1][2] = sbox_inv[(*s)[3][2]];
	(*s)[3][2] = sbox_inv[temp];

	temp = (*s)[0][3];
	(*s)[0][3] = sbox_inv[(*s)[1][3]];
	(*s)[1][3] = sbox_inv[(*s)[2][3]];
	(*s)[2][3] = sbox_inv[(*s)[3][3]];
	(*s)[3][3] = sbox_inv[temp];
}

static void mix_columns_inv(aes_state s) {
	int r;

	for (r = 0; r < NB; r++) {
		uint8_t allXOR = s[r][0] ^ s[r][1] ^ s[r][2] ^ s[r][3];
		uint8_t allXORtimex3 = XTM(XTM(XTM(allXOR)));
		uint8_t temp0 = s[r][0];
		uint8_t temp1 = s[r][1];

		s[r][0] = s[r][0] ^ allXORtimex3 ^ XTM(XTM(s[r][0] ^ s[r][2])) ^ XTM(s[r][0] ^ s[r][1]) ^ allXOR;
		s[r][1] = s[r][1] ^ allXORtimex3 ^ XTM(XTM(s[r][1] ^ s[r][3])) ^ XTM(s[r][1] ^ s[r][2]) ^ allXOR;
		s[r][2] = s[r][2] ^ allXORtimex3 ^ XTM(XTM(s[r][2] ^ temp0  )) ^ XTM(s[r][2] ^ s[r][3]) ^ allXOR;
		s[r][3] = s[r][3] ^ allXORtimex3 ^ XTM(XTM(s[r][3] ^ temp1  )) ^ XTM(s[r][3] ^ temp0  ) ^ allXOR;
	}
}

static void __attribute__((unused)) aes_encrypt_block_inv(aes_state* aes_state, aes_word* round_keys) {
	add_round_key(NR, *aes_state, round_keys);

	int round;
	for (round = NR - 1; round > 0; round--) {
		sub_shift_rows_inv(aes_state);
		add_round_key(round, *aes_state, round_keys);
		mix_columns_inv(*aes_state);
	}

	sub_shift_rows_inv(aes_state);
	add_round_key(0, *aes_state, round_keys);
}

/* Block utils */

static void blockcpy(aes_block* dst, const aes_block* src) {
	int i;

	for (i = 0; i < BL; i++) {
		(*dst)[i] = (*src)[i];
	}
}

static void blockxor(aes_block *Z, aes_block *Y) {
	int i;

	for (i = 0; i < BL; i++) {
		(*Z)[i] ^= (*Y)[i];
	}
}

static void gf128_mult(aes_block* Z, const aes_block* X, const aes_block* Y) {
	aes_block V;
	memset(V, 0, BL);

	aes_block Z_temp;
	memset(Z_temp, 0, BL);

	memcpy(V, *Y, BL);

	int i;
	for (i = 0; i < BL * 8; i++) {
		if (BIT_AT(*X, i)) {
			blockxor(&Z_temp, &V);
		}

		uint8_t temp = (V)[0] << 7;

		// LSB_1(V) == 1
		if ((V)[BL - 1] & 0x1) {
			(V)[0] = ((V)[0] >> 1) ^ GF128_R;
		}
		// LSB_1(V) == 0
		else {
			(V)[0] = ((V)[0] >> 1);
		}

		int j;
		for (j = BL - 1; j > 1; j--) {
			(V)[j] = ((V)[j] >> 1) | ((V)[j - 1] << 7);
		}

		V[1] = (V[1] >> 1) | temp;
	}

	memcpy(Z, Z_temp, BL);
}

static void ghash(aes_block* out, uint8_t *X, int xlen, const aes_block* H) {
	int i;
	uint8_t *pX = X;

	for (i = 0; i <= xlen - BL; i += BL) {
		blockxor(out, (aes_block*)pX);
		gf128_mult(out, out, H);

		pX += BL;
	}

	if (i < xlen) {
		aes_block end_x;

		int j;
		for (j = i; j < xlen; j++) {
			end_x[j - i] = X[j];
		}
		for (j = xlen; j < i + BL; j++) {
			end_x[j - i] = 0;
		}

		blockxor(out, &end_x);
		gf128_mult(out, out, H);
	}
}

static void block_inc32(aes_block* X) {
	uint32_t temp = ((uint32_t)(*X)[BL - 1]) |
		((uint32_t)(*X)[BL - 2] << 8) |
		((uint32_t)(*X)[BL - 3] << 16) |
		((uint32_t)(*X)[BL - 4] << 24);

	temp++;

	(*X)[BL - 1] = (uint8_t)((temp));
	(*X)[BL - 2] = (uint8_t)((temp) >> 8);
	(*X)[BL - 3] = (uint8_t)((temp) >> 16);
	(*X)[BL - 4] = (uint8_t)((temp) >> 24);
}

static void gctr(aes_block* CB, uint8_t* X, int xlen, const aes_word rk[NB * (NR + 1)]) {
	int i, j;
	uint8_t* pX = X;

	aes_block aes_encrypt_blockCB;
	for (i = 0; i < xlen - BL; i += BL) {
		blockcpy(&aes_encrypt_blockCB, CB);
		aes_encrypt_block((aes_state*)(&aes_encrypt_blockCB), rk);

		for (j = 0; j < BL; j++) {
			(pX)[j] ^= aes_encrypt_blockCB[j];
		}

		block_inc32(CB);
		pX += BL;
	}

	aes_encrypt_block((aes_state *)CB, rk);

	for (j = 0; j < xlen - i; j++) {
		(pX)[j] ^= (*CB)[j];
	}
}

/* Public */

void aes_init(aes_gcm_ctx* ctx, const aes_key aes_key) {
	key_expand(aes_key, (ctx->round_keys));
}

void aes_gcm_init(aes_gcm_ctx* ctx, const aes_key aes_key, uint8_t* IV, uint32_t IVlen) {
	key_expand(aes_key, (ctx->round_keys));
	memset(ctx->H, 0, BL);

	// zero block as H
	aes_encrypt_block((aes_state*)(&(ctx->H)), ctx->round_keys);

	if (IVlen == 12) {
		uint32_t i;
		memset(ctx->J0, 0, BL);

		for (i = 0; i < IVlen; i++) {
			ctx->J0[i] = IV[i];
		}

		ctx->J0[BL - 1] = 1;
	}
	else {
		// combine (IV, 0, IVlen) together.
		// calculate the G_HASH of (IV, 0, IVlen)
		memset(ctx->J0, 0, BL);
		ghash(&(ctx->J0), IV, IVlen, &(ctx->H));

		aes_block temp;
		memset(temp, 0, BL);

		uint32_t IVlen8 = IVlen * 8;
		temp[BL - 1] = (uint8_t)(IVlen8);
		temp[BL - 2] = (uint8_t)(IVlen8 >> 8);
		temp[BL - 3] = (uint8_t)(IVlen8 >> 16);
		temp[BL - 4] = (uint8_t)(IVlen8 >> 24);

		ghash(&(ctx->J0), temp, BL, &(ctx->H));
	}
}

void aes_gcm_encrypt(const aes_gcm_ctx* ctx, uint8_t* P, uint32_t Plen, uint8_t* A, uint32_t Alen, uint8_t *T, uint32_t Tlen) {
	aes_block J0;

	blockcpy(&J0, &(ctx->J0));
	block_inc32(&J0);

	// encrypt plain text
	gctr(&J0, P, Plen, ctx->round_keys);

	// combinate S = (A, 0^v, C, 0^u, Alen, Clen); Clen == Plen.
	// compute the GHASH value S from the combination  (A, 0^v, C, 0^u, Alen, Clen).
	aes_block S;
	memset(S, 0, BL);

	ghash(&S, A, Alen, &(ctx->H));
	ghash(&S, P, Plen, &(ctx->H));

	aes_block s_end;
	memset(s_end, 0, 4);

	uint32_t Alen8 = Alen << 3;  // change byte-length to bit-length.
	s_end[4 ] = (uint8_t)(Alen8 >> 24);
	s_end[5 ] = (uint8_t)(Alen8 >> 16);
	s_end[6 ] = (uint8_t)(Alen8 >>  8);
	s_end[7 ] = (uint8_t)(Alen8);
	memset(s_end + 8, 0, 4);

	uint32_t Plen8 = Plen << 3; // change byte-length to bit-length.
	s_end[12] = (uint8_t)(Plen8 >> 24);
	s_end[13] = (uint8_t)(Plen8 >> 16);
	s_end[14] = (uint8_t)(Plen8 >>  8);
	s_end[15] = (uint8_t)(Plen8	  );

	ghash(&S, s_end, BL, &(ctx->H));

	// encrypt the hash value S
	blockcpy(&J0, &(ctx->J0));
	gctr(&J0, (uint8_t *)S, BL, ctx->round_keys);

	uint32_t i;
	// return the Tag;
	for (i = 0; i < Tlen; i++) {
		T[i] = S[i];
	}
}

int aes_gcm_decrypt(aes_gcm_ctx* ctx, uint8_t* C, uint32_t Clen, uint8_t* A, uint32_t Alen, uint8_t *T, uint32_t Tlen) {
	aes_block J0;

	// combinate S = (A, 0^v, C, 0^u, Alen, Clen); Clen == Plen.
	// compute the GHASH value S from the combination  (A, 0^v, C, 0^u, Alen, Clen).
	aes_block S;
	memset(S, 0, BL);

	ghash(&S, A, Alen, &(ctx->H));
	ghash(&S, C, Clen, &(ctx->H));

	aes_block s_end;
	memset(s_end, 0, 4);

	uint32_t Alen8 = Alen << 3;  // change byte-length to bit-length.
	s_end[ 4] = (uint8_t)(Alen8 >> 24);
	s_end[ 5] = (uint8_t)(Alen8 >> 16);
	s_end[ 6] = (uint8_t)(Alen8 >>  8);
	s_end[ 7] = (uint8_t)(Alen8      );
	memset(s_end + 8, 0, 4);

	uint32_t Clen8 = Clen << 3; // change byte-length to bit-length.
	s_end[12] = (uint8_t)(Clen8 >> 24);
	s_end[13] = (uint8_t)(Clen8 >> 16);
	s_end[14] = (uint8_t)(Clen8 >>  8);
	s_end[15] = (uint8_t)(Clen8      );

	ghash(&S, s_end, BL, &(ctx->H));

	// encrypt the hash value S
	blockcpy(&J0, &(ctx->J0));
	gctr(&J0, (uint8_t *)S, BL, ctx->round_keys);

	uint32_t i;
	// validate the Tag;
	/* TapLab 2026-12-17: compare the entire 16-byte tag before returning. */
	volatile uint8_t diff = 0;
	if (Tlen != BL) return 0;
	for (i = 0; i < BL; i++) diff |= T[i] ^ S[i];
	if (diff) return 0;

	blockcpy(&J0, &(ctx->J0));
	block_inc32(&J0);

	// decrypt plain text
	gctr(&J0, C, Clen, ctx->round_keys);

	return 1;
}

