#include <fdk-aac/aacenc_lib.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

/* fdk_encode AOT BITRATE IN OUT: 16-bit stereo PCM at 44.1 kHz to ADTS; AOT 2 = AAC-LC, 5 = HE-AAC, 29 = HE-AAC v2 */
int main(int argc, char **argv) {
	HANDLE_AACENCODER encoder;
	if (argc != 5 || aacEncOpen(&encoder, 0, 2) != AACENC_OK)
		return 1;
	aacEncoder_SetParam(encoder, AACENC_AOT, atoi(argv[1]));
	aacEncoder_SetParam(encoder, AACENC_SAMPLERATE, 44100);
	aacEncoder_SetParam(encoder, AACENC_CHANNELMODE, MODE_2);
	aacEncoder_SetParam(encoder, AACENC_BITRATE, atoi(argv[2]));
	aacEncoder_SetParam(encoder, AACENC_TRANSMUX, TT_MP4_ADTS);
	AACENC_InfoStruct info;
	if (aacEncEncode(encoder, NULL, NULL, NULL, NULL) != AACENC_OK || aacEncInfo(encoder, &info) != AACENC_OK)
		return 2;

	FILE *in = fopen(argv[3], "rb");
	FILE *out = fopen(argv[4], "wb");
	if (!in || !out)
		return 3;
	static short pcm[2048 * 2];
	static unsigned char adts[8192];
	while (true) {
		int frames = fread(pcm, 4, info.frameLength, in);
		void *in_buffer = pcm, *out_buffer = adts;
		int in_size = frames * 4, in_id = IN_AUDIO_DATA, in_element = 2;
		int out_size = sizeof(adts), out_id = OUT_BITSTREAM_DATA, out_element = 1;
		AACENC_BufDesc in_desc = { 1, &in_buffer, &in_id, &in_size, &in_element };
		AACENC_BufDesc out_desc = { 1, &out_buffer, &out_id, &out_size, &out_element };
		AACENC_InArgs in_args = { frames ? frames * 2 : -1, 0 };
		AACENC_OutArgs out_args = { 0 };
		AACENC_ERROR err = aacEncEncode(encoder, &in_desc, &out_desc, &in_args, &out_args);
		if (err == AACENC_ENCODE_EOF)
			break;
		if (err != AACENC_OK)
			return 4;
		fwrite(adts, 1, out_args.numOutBytes, out);
	}
	fclose(out);
	fclose(in);
	aacEncClose(&encoder);
	return 0;
}
