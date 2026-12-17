#pragma once

#define ADDR_msg_alloc							0xA0204AAC
#define ADDR_msg_send							0xA0204E00
#define ADDR_msg_get_id							0xA0204F04
#define ADDR_msg_get_payload					0xA0204F1C

#define ADDR_set_cpu_clock_hi					0xA08EE874
#define ADDR_set_cpu_clock_low					0xA08EE88C

#define ADDR_audio_path_config					0xA8512944
#define ADDR_dsp_get_pcm_play_buffer			0xA0AE8263
#define ADDR_dsp_send_cmd						0xA0AE86AB
#define ADDR_dsp_raise_int						0xA0AE8619
#define ADDR_aud_hisr_group0					0xA8557B20

#define ADDR_pcm_player							0xA8765764
#define ADDR_pcm_player_set_dsp_params			0xA096F0F0
#define ADDR_pcm_player_fill_alaw				0xA096F368
#define ADDR_pcm_player_fill_ulaw				0xA096F2E0
#define ADDR_pmic_dac_sample_rate_resume		0xA0A8FE6C

#define ADDR_sacc_soft_state					0xA8558120
#define ADDR_sddsacc_process					0xA082A1C4
#define ADDR_sacc_session_start_skip			0xA08295A8
#define ADDR_sacc_session_stop_skip				0xA08296C8
#define ADDR_sddsacc_ind_mp3_ready				0xA0829788
#define ADDR_sddsacc_ind_aac_ready				0xA082981C
#define ADDR_sddsacc_ind_output_finished		0xA08298B0
#define ADDR_sddsacc_ind_postfilter_done		0xA0829934
#define ADDR_sddsacc_ind_volume_done			0xA08299B8
#define ADDR_sddsacc_ind_mute_done				0xA0829A3C
