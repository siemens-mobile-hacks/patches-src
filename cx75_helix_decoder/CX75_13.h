#pragma once

#define ADDR_msg_alloc							0xA02049E8
#define ADDR_msg_send							0xA0204D3C
#define ADDR_msg_get_id							0xA0204E40
#define ADDR_msg_get_payload					0xA0204E58

#define ADDR_set_cpu_clock_hi					0xA08EC368
#define ADDR_set_cpu_clock_low					0xA08EC380

#define ADDR_audio_path_config					0xA8512940
#define ADDR_dsp_get_pcm_play_buffer			0xA0AE5C53
#define ADDR_dsp_send_cmd						0xA0AE609B
#define ADDR_dsp_raise_int						0xA0AE6009
#define ADDR_aud_hisr_group0					0xA85579A4

#define ADDR_pcm_player							0xA8765584
#define ADDR_pcm_player_set_dsp_params			0xA096CAC4
#define ADDR_pcm_player_fill_alaw				0xA096CD3C
#define ADDR_pcm_player_fill_ulaw				0xA096CCB4
#define ADDR_pmic_dac_sample_rate_resume		0xA0A8DB44

#define ADDR_sacc_soft_state					0xA8557FA4
#define ADDR_sddsacc_process					0xA0828178
#define ADDR_sacc_session_start_skip			0xA082755C
#define ADDR_sacc_session_stop_skip				0xA082767C
#define ADDR_sddsacc_ind_mp3_ready				0xA082773C
#define ADDR_sddsacc_ind_aac_ready				0xA08277D0
#define ADDR_sddsacc_ind_output_finished		0xA0827864
#define ADDR_sddsacc_ind_postfilter_done		0xA08278E8
#define ADDR_sddsacc_ind_volume_done			0xA082796C
#define ADDR_sddsacc_ind_mute_done				0xA08279F0
