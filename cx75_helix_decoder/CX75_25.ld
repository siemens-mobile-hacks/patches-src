memcpy = 0xA0EF45F4;
memmove = 0xA0EF4608;
memset = 0xA0EF461C;
malloc = 0xA0203C24;
calloc = 0xA07F049C;
free = 0xA0203C8C;

SECTIONS {
	/* Unused tail of the firmware partition before the resource partition (all 0xFF in CX75sw25). */
	.text 0xA0FE0000 : {
		*(.text*)
		*(.rodata*)
		*/codec-helix/*(.data*)
		*libgcc.a:*(.text* .rodata*)
	}
	ASSERT(SIZEOF(.text) <= 0xA10C0000 - 0xA0FE0000, "patch body does not fit into the firmware partition tail")
	.wav_format_check 0xA08D88CC : {
		KEEP(*(.jump.wav_format_check))
	}
	.wav_rate_lookup 0xA08D8EA8 : {
		KEEP(*(.jump.wav_rate_lookup))
	}
	.pcm_player_open_rate 0xA096F14C : {
		KEEP(*(.jump.pcm_player_open_rate))
	}
	.pcm_player_copy_frame 0xA096EB70 : {
		KEEP(*(.jump.pcm_player_copy_frame))
	}
	.pcm_player_clear_ram_frame 0xA096EC0C : {
		KEEP(*(.jump.pcm_player_clear_ram_frame))
	}
	.pcm_player_clear_dsp_frame 0xA096EC40 : {
		KEEP(*(.jump.pcm_player_clear_dsp_frame))
	}
	.pcm_player_buffer_end 0xA096ED14 : {
		KEEP(*(.jump.pcm_player_buffer_end))
	}
	.pmic_dac_sample_rate 0xA0A8FE40 : {
		KEEP(*(.jump.pmic_dac_sample_rate))
	}
	.pcm0_biquad 0xA0A69488 : {
		KEEP(*(.data.pcm0_biquad))
	}
	.pcm_player_set_dsp_params_ref 0xA096F2BC : {
		KEEP(*(.ref.pcm_player_set_dsp_params))
	}
	.sacc_session_start 0xA0829594 : {
		KEEP(*(.jump.sacc_session_start))
	}
	.sacc_session_stop 0xA08296B4 : {
		KEEP(*(.jump.sacc_session_stop))
	}
	.sacc_request_job 0xA0829D94 : {
		KEEP(*(.jump.sacc_request_job))
	}
	.mpegplayer_dl_pcm0_source 0xA08DBDA8 : {
		KEEP(*(.jump.mpegplayer_dl_pcm0_source))
	}
	.sacc_process 0xA0A563C4 : {
		KEEP(*(.ref.sacc_process))
	}
	/DISCARD/ : { *(*) }
}
