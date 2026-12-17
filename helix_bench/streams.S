	.section .rodata.mp3_128, "a"
	.balign 4
	.global mp3_128_start, mp3_128_end
mp3_128_start:
	.incbin "mp3_128.mp3"
mp3_128_end:
	.section .rodata.mp3_320, "a"
	.balign 4
	.global mp3_320_start, mp3_320_end
mp3_320_start:
	.incbin "mp3_320.mp3"
mp3_320_end:
	.section .rodata.aac_lc, "a"
	.balign 4
	.global aac_lc_start, aac_lc_end
aac_lc_start:
	.incbin "aac_lc.aac"
aac_lc_end:
	.section .rodata.he_aac, "a"
	.balign 4
	.global he_aac_start, he_aac_end
he_aac_start:
	.incbin "he_aac.aac"
he_aac_end:
	.section .rodata.he_aac_v2, "a"
	.balign 4
	.global he_aac_v2_start, he_aac_v2_end
he_aac_v2_start:
	.incbin "he_aac_v2.aac"
he_aac_v2_end:
