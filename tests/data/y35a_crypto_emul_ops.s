// Reference encodings for the 24 ARMv8.0 Crypto + CRC32 instructions that
// native-y35a-a53-crypto-emul-v1.patch emulates. Assemble with:
//   clang -arch arm64 -march=armv8-a+crypto+crc -c y35a_crypto_emul_ops.s
	.text
	aese	v7.16b, v4.16b
	aesd	v1.16b, v30.16b
	aesmc	v7.16b, v4.16b
	aesimc	v31.16b, v0.16b
	pmull	v4.1q, v0.1d, v16.1d
	pmull2	v29.1q, v3.2d, v17.2d
	sha1c	q1, s2, v3.4s
	sha1p	q4, s5, v6.4s
	sha1m	q7, s8, v9.4s
	sha1h	s10, s11
	sha1su0	v12.4s, v13.4s, v14.4s
	sha1su1	v15.4s, v16.4s
	sha256h	q17, q18, v19.4s
	sha256h2	q20, q21, v22.4s
	sha256su0	v23.4s, v24.4s
	sha256su1	v25.4s, v26.4s, v27.4s
	crc32b	w0, w1, w2
	crc32h	w3, w4, w5
	crc32w	w6, w7, w8
	crc32x	w9, w10, x11
	crc32cb	w12, w13, w14
	crc32ch	w15, w16, w17
	crc32cw	w18, w19, w20
	crc32cx	w21, w22, x23
	// extra positive: 0x4e2868e7 (brief's reference word; Rn=7)
	aesmc	v7.16b, v7.16b
	// negatives: must NOT decode
	pmull	v0.8h, v1.8b, v2.8b
	pmull2	v0.8h, v1.16b, v2.16b
	udiv	w0, w1, w2
	lslv	x0, x1, x2
	add	v0.4s, v1.4s, v2.4s
	stxr	wzr, x1, [x2]
	ldxr	x1, [x2]
	ret
