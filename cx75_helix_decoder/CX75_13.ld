memcpy = 0xA0EF1F08;
memmove = 0xA0EF1F1C;
memset = 0xA0EF1F30;
malloc = 0xA0203B60;
calloc = 0xA07EEAA4;
free = 0xA0203BC8;

SECTIONS {
	/* Unused tail of the firmware partition after the ElfPack areas (0xA0FD4000-0xA0FDD000), before the resource partition. */
	.text 0xA0FE0000 : {
		*(.text*)
		*(.rodata*)
		*/codec-helix/*(.data*)
		*libgcc.a:*(.text* .rodata*)
	}
	ASSERT(SIZEOF(.text) <= 0xA10C0000 - 0xA0FE0000, "patch body does not fit into the firmware partition tail")
	.wav_format_check 0xA08D63C0 : {
		KEEP(*(.jump.wav_format_check))
	}
	.wav_rate_lookup 0xA08D699C : {
		KEEP(*(.jump.wav_rate_lookup))
	}
	.pcm_player_open_rate 0xA096CB20 : {
		KEEP(*(.jump.pcm_player_open_rate))
	}
	.pcm_player_copy_frame 0xA096C544 : {
		KEEP(*(.jump.pcm_player_copy_frame))
	}
	.pcm_player_clear_ram_frame 0xA096C5E0 : {
		KEEP(*(.jump.pcm_player_clear_ram_frame))
	}
	.pcm_player_clear_dsp_frame 0xA096C614 : {
		KEEP(*(.jump.pcm_player_clear_dsp_frame))
	}
	.pcm_player_buffer_end 0xA096C6E8 : {
		KEEP(*(.jump.pcm_player_buffer_end))
	}
	.pmic_dac_sample_rate 0xA0A8DB18 : {
		KEEP(*(.jump.pmic_dac_sample_rate))
	}
	.pcm0_biquad 0xA0A66C38 : {
		KEEP(*(.data.pcm0_biquad))
	}
	.pcm_player_set_dsp_params_ref 0xA096CC90 : {
		KEEP(*(.ref.pcm_player_set_dsp_params))
	}
	.sacc_session_start 0xA0827548 : {
		KEEP(*(.jump.sacc_session_start))
	}
	.sacc_session_stop 0xA0827668 : {
		KEEP(*(.jump.sacc_session_stop))
	}
	.sacc_request_job 0xA0827D48 : {
		KEEP(*(.jump.sacc_request_job))
	}
	.mpegplayer_dl_pcm0_source 0xA08D989C : {
		KEEP(*(.jump.mpegplayer_dl_pcm0_source))
	}
	.sacc_process 0xA0A53C94 : {
		KEEP(*(.ref.sacc_process))
	}
	/DISCARD/ : { *(*) }
}
