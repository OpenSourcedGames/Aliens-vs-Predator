/* Video e musica do AvP em Bink/Smacker, decodificados pelo FFmpeg.
 *
 * [Claude 16/12/2026] Reescrito para o FFmpeg 7.1 do portlibs do Switch. O original (2019) usava
 * avpicture_*, avcodec_decode_video2/audio4, AVStream.codec, AVFrame.channel_layout e
 * av_register_all, todos removidos. Mudancas alem da API:
 *  - FMVHandle passou a uintptr_t (era unsigned int e truncava o ponteiro em 64 bits);
 *  - o audio sai sempre em PCM 16 bits pelo swresample, numa fila maior, sem o alSourceStop a cada
 *    buffer que o original fazia (estalos);
 *  - o ritmo do video segue o relogio (quadros devidos = tempo x fps);
 *  - os caminhos sao resolvidos pelo diretorio do jogo (GetGameFilePath) e o video e reduzido para
 *    caber nos 640x480 da superficie de menu;
 *  - videos bloqueantes (logos, intro das campanhas) processam eventos (HOME continua funcionando)
 *    e podem ser pulados com qualquer botao.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "fixer.h"
#include "bink.h"
#include "diag.h"

#include "SDL.h"
#include <AL/al.h>
#include <AL/alc.h>

#include "libavcodec/avcodec.h"
#include "libavformat/avformat.h"
#include "libavutil/avutil.h"
#include "libavutil/channel_layout.h"
#include "libavutil/imgutils.h"
#include "libswscale/swscale.h"
#include "libswresample/swresample.h"

extern int SoundSys_IsOn(void);
extern void DrawAvpMenuBink(unsigned char *buf, int width, int height, int pitch);
extern float PlatVolumeToGain(int volume);
extern void FlipBuffers(void);
extern void ClearScreenToBlack(void);
extern void CheckForWindowsMessages(void);
extern int DebouncedGotAnyKey;
extern char *GetGameFilePath(const char *filename);

#define AUDIOQUEUESIZE   24
#define MENU_MAX_WIDTH   640
#define MENU_MAX_HEIGHT  480

static BOOL binkInitialized = FALSE;

struct binkMovie
{
	AVFormatContext   *avContext;
	AVIOContext       *avio;   /* leitura propria: o FFmpeg tomava "sdmc:" por protocolo de rede */
	FILE              *file;
	AVPacket          *packet;
	BOOL               looping;
	BOOL               eof;
	BOOL               blocking; /* filme que para o jogo (logos, intro): pode esperar a fila de audio */

	/* video */
	int                videoStreamIndex;
	AVCodecContext    *videoCodecContext;
	AVFrame           *videoFrame;
	struct SwsContext *videoScaleContext;
	uint8_t           *videoScaleData[4];
	int                videoScaleLinesize[4];
	int                videoScaleWidth;
	int                videoScaleHeight;
	enum AVPixelFormat videoScaleFormat;
	BOOL               videoFixedSize;   /* tamanho pedido pelo chamador (FMV em textura) */
	BOOL               videoHasImage;
	double             videoFrameRate;
	long               videoFramesDecoded;
	Uint32             timeStart;

	/* audio */
	int                audioStreamIndex;
	AVCodecContext    *audioCodecContext;
	AVFrame           *audioFrame;
	SwrContext        *swr;
	uint8_t           *audioBuf;
	int                audioBufSamples;

	BOOL               alInited;
	ALuint             alSource;
	ALuint             alBuffers[AUDIOQUEUESIZE];
	ALuint             alFreeBuffers[AUDIOQUEUESIZE];
	int                alNumFreeBuffers;
	int                alNumChannels;
	ALenum             alFormat;
	int                alSampleRate;
	float              gain;
};

/*-----------------------------------------------------------------------------------------------*/

static void BinkInitMovieStruct(struct binkMovie *m)
{
	memset(m, 0, sizeof(*m));
	m->videoStreamIndex = -1;
	m->audioStreamIndex = -1;
	m->gain = 1.0f;
}

static float VolumeToGain(int volume)
{
	/* avp_intro.cpp declara PlayBinkedFMV com um parametro so, entao o volume pode vir lixo. */
	if (volume < 0 || volume > 127)
		volume = 127;
	return PlatVolumeToGain(volume);
}

static void BinkReleaseMovie(struct binkMovie *m)
{
	if (m->alInited) {
		alSourceStop(m->alSource);
		alSourcei(m->alSource, AL_BUFFER, 0);
		alDeleteSources(1, &m->alSource);
		alDeleteBuffers(AUDIOQUEUESIZE, m->alBuffers);
	}
	if (m->videoScaleData[0])
		av_freep(&m->videoScaleData[0]);
	if (m->videoScaleContext)
		sws_freeContext(m->videoScaleContext);
	if (m->swr)
		swr_free(&m->swr);
	if (m->audioBuf)
		av_freep(&m->audioBuf);
	if (m->videoFrame)
		av_frame_free(&m->videoFrame);
	if (m->audioFrame)
		av_frame_free(&m->audioFrame);
	if (m->videoCodecContext)
		avcodec_free_context(&m->videoCodecContext);
	if (m->audioCodecContext)
		avcodec_free_context(&m->audioCodecContext);
	if (m->packet)
		av_packet_free(&m->packet);
	if (m->avContext)
		avformat_close_input(&m->avContext);
	if (m->avio) {
		av_freep(&m->avio->buffer);
		avio_context_free(&m->avio);
	}
	if (m->file)
		fclose(m->file);

	BinkInitMovieStruct(m);
}

/* [Claude 16/12/2026] E/S do FFmpeg por FILE*: o caminho "sdmc:/..." era lido como URL e o
 * avformat_open_input falhava com AVERROR_PROTOCOL_NOT_FOUND em todos os videos e musicas. */
static int AvioRead(void *opaque, uint8_t *buf, int size)
{
	size_t n = fread(buf, 1, (size_t)size, (FILE *)opaque);
	return n > 0 ? (int)n : AVERROR_EOF;
}

static int64_t AvioSeek(void *opaque, int64_t offset, int whence)
{
	FILE *f = (FILE *)opaque;
	if (whence & AVSEEK_SIZE) {
		long cur = ftell(f);
		fseek(f, 0, SEEK_END);
		long size = ftell(f);
		fseek(f, cur, SEEK_SET);
		return size;
	}
	if (fseek(f, (long)offset, whence & ~AVSEEK_FORCE) != 0)
		return -1;
	return ftell(f);
}

static AVCodecContext *OpenDecoder(AVStream *st)
{
	const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
	if (!codec)
		return NULL;
	AVCodecContext *ctx = avcodec_alloc_context3(codec);
	if (!ctx)
		return NULL;
	if (avcodec_parameters_to_context(ctx, st->codecpar) < 0 || avcodec_open2(ctx, codec, NULL) < 0) {
		avcodec_free_context(&ctx);
		return NULL;
	}
	return ctx;
}

/*-----------------------------------------------------------------------------------------------*/
/* audio */

static void ReclaimAudioBuffers(struct binkMovie *m)
{
	ALint processed = 0;
	alGetSourcei(m->alSource, AL_BUFFERS_PROCESSED, &processed);
	while (processed-- > 0) {
		ALuint buffer = 0;
		alSourceUnqueueBuffers(m->alSource, 1, &buffer);
		if (buffer != 0 && m->alNumFreeBuffers < AUDIOQUEUESIZE)
			m->alFreeBuffers[m->alNumFreeBuffers++] = buffer;
	}
}

static BOOL InitAudioOutput(struct binkMovie *m, AVFrame *f)
{
	int inChannels = f->ch_layout.nb_channels;
	AVChannelLayout outLayout;

	m->alNumChannels = (inChannels >= 2) ? 2 : 1;
	av_channel_layout_default(&outLayout, m->alNumChannels);
	m->alFormat = (m->alNumChannels == 2) ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
	m->alSampleRate = f->sample_rate;

	if (swr_alloc_set_opts2(&m->swr, &outLayout, AV_SAMPLE_FMT_S16, f->sample_rate,
	                        &f->ch_layout, (enum AVSampleFormat)f->format, f->sample_rate, 0, NULL) < 0
	    || swr_init(m->swr) < 0) {
		avp_diag("bink: swresample falhou (%d canais, formato %d)", inChannels, f->format);
		return FALSE;
	}

	alGenSources(1, &m->alSource);
	alGenBuffers(AUDIOQUEUESIZE, m->alBuffers);
	alSource3f(m->alSource, AL_POSITION, 0.0f, 0.0f, 0.0f);
	alSource3f(m->alSource, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
	alSourcef(m->alSource, AL_ROLLOFF_FACTOR, 0.0f);
	alSourcei(m->alSource, AL_SOURCE_RELATIVE, AL_TRUE);
	alSourcef(m->alSource, AL_PITCH, 1.0f);
	alSourcef(m->alSource, AL_GAIN, m->gain);
	for (int i = 0; i < AUDIOQUEUESIZE; i++)
		m->alFreeBuffers[i] = m->alBuffers[i];
	m->alNumFreeBuffers = AUDIOQUEUESIZE;
	m->alInited = TRUE;
	avp_diag("bink: audio iniciado: %d canais -> %d, %d Hz, formato %d, ganho %.3f, erroAL=0x%x",
	         inChannels, m->alNumChannels, m->alSampleRate, f->format, m->gain, (unsigned)alGetError());
	return TRUE;
}

static void QueueAudioFrame(struct binkMovie *m, AVFrame *f)
{
	if (!SoundSys_IsOn())
		return;
	if (!m->alInited && !InitAudioOutput(m, f))
		return;

	ReclaimAudioBuffers(m);
	/* Fila cheia, so nos filmes que param o jogo: espera o OpenAL tocar um pedaco (ate 300 ms) em
	 * vez de descartar audio. Musica, fundo do menu e telas na fase nunca esperam: em 17/12/2026 a
	 * espera valia para todos e derrubou a taxa de quadros do jogo e da abertura. */
	if (m->blocking)
	{
		Uint32 limit = SDL_GetTicks() + 300;
		while (m->alNumFreeBuffers == 0 && SDL_GetTicks() < limit) {
			ALint state = 0;
			alGetSourcei(m->alSource, AL_SOURCE_STATE, &state);
			if (state != AL_PLAYING)
				alSourcePlay(m->alSource);
			SDL_Delay(2);
			ReclaimAudioBuffers(m);
		}
	}
	if (m->alNumFreeBuffers == 0)
		return;

	int outSamples = swr_get_out_samples(m->swr, f->nb_samples);
	if (outSamples > m->audioBufSamples) {
		av_freep(&m->audioBuf);
		if (av_samples_alloc(&m->audioBuf, NULL, m->alNumChannels, outSamples, AV_SAMPLE_FMT_S16, 0) < 0)
			return;
		m->audioBufSamples = outSamples;
	}
	int got = swr_convert(m->swr, &m->audioBuf, outSamples, (const uint8_t **)f->extended_data, f->nb_samples);
	if (got <= 0)
		return;

	ALuint buffer = m->alFreeBuffers[--m->alNumFreeBuffers];
	alBufferData(buffer, m->alFormat, m->audioBuf, got * m->alNumChannels * 2, m->alSampleRate);
	alSourceQueueBuffers(m->alSource, 1, &buffer);

	ALint state = 0;
	alGetSourcei(m->alSource, AL_SOURCE_STATE, &state);
	if (state != AL_PLAYING)
		alSourcePlay(m->alSource);

	{
		static int diagQueued = 0;
		if (diagQueued < 3) {
			ALfloat g = 0;
			alGetSourcef(m->alSource, AL_GAIN, &g);
			alGetSourcei(m->alSource, AL_SOURCE_STATE, &state);
			avp_diag("bink: audio na fila: %d amostras, ganho %.3f, estado 0x%x, erroAL=0x%x",
			         got, g, (unsigned)state, (unsigned)alGetError());
			diagQueued++;
		}
	}
}

/*-----------------------------------------------------------------------------------------------*/
/* video */

static void ConvertVideoFrame(struct binkMovie *m, AVFrame *f)
{
	if (m->videoScaleContext == NULL) {
		if (!m->videoFixedSize) {
			int w = f->width, h = f->height;
			if (w > MENU_MAX_WIDTH) { h = h * MENU_MAX_WIDTH / w; w = MENU_MAX_WIDTH; }
			if (h > MENU_MAX_HEIGHT) { w = w * MENU_MAX_HEIGHT / h; h = MENU_MAX_HEIGHT; }
			m->videoScaleWidth = w & ~1;
			m->videoScaleHeight = h & ~1;
			m->videoScaleFormat = AV_PIX_FMT_RGB565;
		}
		m->videoScaleContext = sws_getContext(f->width, f->height, (enum AVPixelFormat)f->format,
		                                      m->videoScaleWidth, m->videoScaleHeight, m->videoScaleFormat,
		                                      SWS_BILINEAR, NULL, NULL, NULL);
		if (m->videoScaleContext == NULL)
			return;
		if (av_image_alloc(m->videoScaleData, m->videoScaleLinesize, m->videoScaleWidth, m->videoScaleHeight,
		                   m->videoScaleFormat, 16) < 0) {
			sws_freeContext(m->videoScaleContext);
			m->videoScaleContext = NULL;
			return;
		}
	}
	sws_scale(m->videoScaleContext, (const uint8_t * const *)f->data, f->linesize, 0, f->height,
	          m->videoScaleData, m->videoScaleLinesize);
	m->videoHasImage = TRUE;
}

/*-----------------------------------------------------------------------------------------------*/

static void RestartMovie(struct binkMovie *m)
{
	av_seek_frame(m->avContext, -1, 0, AVSEEK_FLAG_BACKWARD);
	if (m->videoCodecContext)
		avcodec_flush_buffers(m->videoCodecContext);
	if (m->audioCodecContext)
		avcodec_flush_buffers(m->audioCodecContext);
	m->videoFramesDecoded = 0;
	m->timeStart = SDL_GetTicks();
	m->eof = FALSE;
}

/* Le um pacote e decodifica o que sair dele. Devolve 0 no fim do arquivo (sem repeticao). */
static int ReadAndDecode(struct binkMovie *m)
{
	if (m->eof)
		return 0;

	if (av_read_frame(m->avContext, m->packet) < 0) {
		if (!m->looping) {
			m->eof = TRUE;
			return 0;
		}
		RestartMovie(m);
		if (av_read_frame(m->avContext, m->packet) < 0) {
			m->eof = TRUE;
			return 0;
		}
	}

	if (m->packet->stream_index == m->videoStreamIndex && m->videoCodecContext) {
		if (avcodec_send_packet(m->videoCodecContext, m->packet) >= 0) {
			while (avcodec_receive_frame(m->videoCodecContext, m->videoFrame) == 0) {
				ConvertVideoFrame(m, m->videoFrame);
				m->videoFramesDecoded++;
			}
		}
	} else if (m->packet->stream_index == m->audioStreamIndex && m->audioCodecContext) {
		if (avcodec_send_packet(m->audioCodecContext, m->packet) >= 0) {
			while (avcodec_receive_frame(m->audioCodecContext, m->audioFrame) == 0)
				QueueAudioFrame(m, m->audioFrame);
		}
	}
	av_packet_unref(m->packet);
	return 1;
}

static int BinkStartMovie(struct binkMovie *m, const char *aFilename, BOOL aLoopFlag, BOOL aFmvFlag, BOOL aMusicFlag)
{
	BinkInitMovieStruct(m);
	m->looping = aLoopFlag;

	if (aFmvFlag) {
		m->videoFixedSize = TRUE;
		m->videoScaleWidth = 128;
		m->videoScaleHeight = 96;
		m->videoScaleFormat = AV_PIX_FMT_RGB24;
	}

	char *path = GetGameFilePath(aFilename);
	m->file = fopen(path, "rb");
	if (m->file == NULL) {
		avp_diag("bink: arquivo nao existe: %s", path);
		free(path);
		BinkReleaseMovie(m);
		return 0;
	}
	unsigned char *ioBuf = av_malloc(64 * 1024);
	m->avio = ioBuf ? avio_alloc_context(ioBuf, 64 * 1024, 0, m->file, AvioRead, NULL, AvioSeek) : NULL;
	m->avContext = avformat_alloc_context();
	if (m->avio == NULL || m->avContext == NULL) {
		if (m->avio == NULL && ioBuf)
			av_free(ioBuf);
		free(path);
		BinkReleaseMovie(m);
		return 0;
	}
	m->avContext->pb = m->avio;
	int opened = avformat_open_input(&m->avContext, path, NULL, NULL);
	if (opened < 0) {
		char err[128];
		av_strerror(opened, err, sizeof(err));
		avp_diag("bink: nao abriu %s (%s)", path, err);
		free(path);
		BinkReleaseMovie(m); /* avformat_open_input ja liberou o contexto; avio e arquivo saem aqui */
		return 0;
	}

	if (avformat_find_stream_info(m->avContext, NULL) < 0) {
		avp_diag("bink: sem informacao de streams em %s", path);
		free(path);
		BinkReleaseMovie(m);
		return 0;
	}

	for (unsigned i = 0; i < m->avContext->nb_streams; i++) {
		AVStream *st = m->avContext->streams[i];
		enum AVMediaType type = st->codecpar->codec_type;
		if (type == AVMEDIA_TYPE_VIDEO && m->videoStreamIndex < 0 && !aMusicFlag) {
			m->videoCodecContext = OpenDecoder(st);
			if (m->videoCodecContext) {
				m->videoStreamIndex = (int)i;
				m->videoFrame = av_frame_alloc();
				AVRational r = st->avg_frame_rate.num ? st->avg_frame_rate : st->r_frame_rate;
				m->videoFrameRate = (r.num && r.den) ? av_q2d(r) : 15.0;
			}
		} else if (type == AVMEDIA_TYPE_AUDIO && m->audioStreamIndex < 0) {
			m->audioCodecContext = OpenDecoder(st);
			if (m->audioCodecContext) {
				m->audioStreamIndex = (int)i;
				m->audioFrame = av_frame_alloc();
			}
		}
	}

	if (m->videoStreamIndex < 0 && m->audioStreamIndex < 0) {
		avp_diag("bink: nenhum decodificador para %s", path);
		free(path);
		BinkReleaseMovie(m);
		return 0;
	}

	m->packet = av_packet_alloc();
	m->timeStart = SDL_GetTicks();
	avp_diag("bink: aberto %s (video %s %.2f fps, audio %s)", path,
	         m->videoStreamIndex >= 0 ? avcodec_get_name(m->videoCodecContext->codec_id) : "-",
	         m->videoFrameRate, m->audioStreamIndex >= 0 ? avcodec_get_name(m->audioCodecContext->codec_id) : "-");
	free(path);
	return 1;
}

/* Avanca o video ate o quadro devido pelo relogio. Devolve 0 quando o filme termina. */
static int BinkUpdateMovie(struct binkMovie *m)
{
	if (!m->avContext)
		return 0;

	if (m->videoStreamIndex < 0) {
		/* so audio: mantem a fila cheia */
		if (m->alInited)
			ReclaimAudioBuffers(m);
		int guard = 0;
		while ((!m->alInited || m->alNumFreeBuffers > 0) && guard++ < 64) {
			if (!ReadAndDecode(m))
				return 0;
			if (m->alInited)
				ReclaimAudioBuffers(m);
		}
		return 1;
	}

	long due = (long)((SDL_GetTicks() - m->timeStart) * m->videoFrameRate / 1000.0) + 1;
	int guard = 0;
	while (m->videoFramesDecoded < due && guard++ < 256) {
		if (!ReadAndDecode(m))
			return 0;
	}
	return 1;
}

static void BinkRenderMovie(struct binkMovie *m)
{
	if (m && m->videoHasImage && m->videoScaleData[0])
		DrawAvpMenuBink(m->videoScaleData[0], m->videoScaleWidth, m->videoScaleHeight, m->videoScaleLinesize[0]);
}

/*-----------------------------------------------------------------------------------------------*/

BOOL BinkSys_Init()
{
	if (binkInitialized)
		return TRUE;
	/* av_register_all nao existe mais: o FFmpeg registra os formatos sozinho. */
	av_log_set_level(AV_LOG_ERROR);
	binkInitialized = TRUE;
	avp_diag("bink: FFmpeg %s pronto", av_version_info());
	return binkInitialized;
}

void BinkSys_Release()
{
	binkInitialized = FALSE;
}

/*-----------------------------------------------------------------------------------------------*/
/* filmes bloqueantes: logos, intro e final das campanhas */

void PlayBinkedFMV(char *filenamePtr, int volume)
{
	struct binkMovie movie;

	if (!binkInitialized)
		BinkSys_Init();

	if (!BinkStartMovie(&movie, filenamePtr, FALSE, FALSE, FALSE))
		return;

	movie.gain = VolumeToGain(volume);
	movie.blocking = TRUE;
	int frames = 0;
	for (;;) {
		CheckForWindowsMessages();
		if (frames > 15 && DebouncedGotAnyKey) {
			avp_diag("bink: %s pulado pelo jogador", filenamePtr);
			break;
		}
		if (!BinkUpdateMovie(&movie))
			break;
		if (movie.alInited)
			alSourcef(movie.alSource, AL_GAIN, movie.gain);
		ClearScreenToBlack();
		BinkRenderMovie(&movie);
		FlipBuffers();
		frames++;
	}

	/* deixa o fim do audio tocar antes de liberar */
	if (movie.alInited && !DebouncedGotAnyKey) {
		ALint state = AL_PLAYING;
		Uint32 limit = SDL_GetTicks() + 1500;
		while (state == AL_PLAYING && SDL_GetTicks() < limit) {
			alGetSourcei(movie.alSource, AL_SOURCE_STATE, &state);
			SDL_Delay(10);
		}
	}
	BinkReleaseMovie(&movie);
}

/*-----------------------------------------------------------------------------------------------*/
/* fundo animado dos menus */

static struct binkMovie menuBackgroundMovie;
static BOOL menuBackgroundStarted = FALSE;

void StartMenuBackgroundBink()
{
	if (!binkInitialized)
		BinkSys_Init();
	if (menuBackgroundStarted)
		BinkReleaseMovie(&menuBackgroundMovie);
	menuBackgroundStarted = BinkStartMovie(&menuBackgroundMovie, "FMVs/Menubackground.bik", TRUE, FALSE, FALSE);
}

int PlayMenuBackgroundBink()
{
	if (!menuBackgroundStarted)
		return 0;

	ClearScreenToBlack();
	if (BinkUpdateMovie(&menuBackgroundMovie)) {
		BinkRenderMovie(&menuBackgroundMovie);
		return 1;
	}
	return 0;
}

void EndMenuBackgroundBink()
{
	if (menuBackgroundStarted)
		BinkReleaseMovie(&menuBackgroundMovie);
	menuBackgroundStarted = FALSE;
}

/*-----------------------------------------------------------------------------------------------*/
/* musica das fases (faixas "de CD" da versao Classic, chamadas pelo cdplayer.c) */

static struct binkMovie musicMovie;
static BOOL musicStarted = FALSE;

int StartMusicBink(char *filenamePtr, BOOL looping)
{
	if (!binkInitialized)
		BinkSys_Init();
	if (!SoundSys_IsOn())
		return 0;
	if (musicStarted)
		BinkReleaseMovie(&musicMovie);
	musicStarted = BinkStartMovie(&musicMovie, filenamePtr, looping, FALSE, TRUE);
	return musicStarted;
}

#if defined(__SWITCH__)
/* [Claude 17/12/2026] Musica das fases mais baixa no modo portatil. As faixas da versao Classic sao
 * masterizadas altas: na TV ficam boas, mas nos alto-falantes do proprio console estouravam.
 * No portatil a musica toca a 50% do volume (ajustavel em sdmc:/switch/avp/musica_portatil.txt,
 * de 0.05 a 1); no dock fica 100%, como antes. O modo e conferido a cada ~1 s, entao encaixar ou
 * tirar do dock no meio da fase ajusta na hora. Efeitos sonoros nao mudam. */
static float MusicOutputScale(void)
{
	extern int avp_switch_docked(void);
	static float handheldScale = -1.0f;
	static float scale = 1.0f;
	static int lastDocked = -1;
	static unsigned calls = 0;

	if (handheldScale < 0.0f) {
		FILE *f = fopen("sdmc:/switch/avp/musica_portatil.txt", "r");
		float v;
		handheldScale = 0.5f;
		if (f) {
			if (fscanf(f, "%f", &v) == 1 && v >= 0.05f && v <= 1.0f)
				handheldScale = v;
			fclose(f);
		}
	}
	if ((calls++ % 60) == 0) {
		int docked = avp_switch_docked();
		if (docked != lastDocked) {
			lastDocked = docked;
			scale = docked ? 1.0f : handheldScale;
			avp_diag("musica: modo %s, volume da musica %.0f%%", docked ? "dock (TV)" : "portatil",
			         scale * 100.0f);
		}
	}
	return scale;
}
#else
static float MusicOutputScale(void) { return 1.0f; }
#endif

int PlayMusicBink(int volume)
{
	if (!musicStarted)
		return 0;
	musicMovie.gain = VolumeToGain(volume) * MusicOutputScale();
	if (musicMovie.alInited)
		alSourcef(musicMovie.alSource, AL_GAIN, musicMovie.gain);
	if (!BinkUpdateMovie(&musicMovie)) {
		/* fim do arquivo: continua "tocando" ate a fila de audio esvaziar */
		if (musicMovie.alInited) {
			ALint state = 0;
			alGetSourcei(musicMovie.alSource, AL_SOURCE_STATE, &state);
			if (state == AL_PLAYING)
				return 1;
		}
		return 0;
	}
	return 1;
}

void EndMusicBink()
{
	if (musicStarted)
		BinkReleaseMovie(&musicMovie);
	musicStarted = FALSE;
}

/*-----------------------------------------------------------------------------------------------*/
/* FMV dentro do jogo (telas de video nas fases) */

FMVHandle CreateBinkFMV(char *filenamePtr)
{
	if (!binkInitialized)
		BinkSys_Init();

	struct binkMovie *movie = malloc(sizeof(struct binkMovie));
	if (!movie)
		return 0;
	if (!BinkStartMovie(movie, filenamePtr, FALSE, TRUE, FALSE)) {
		free(movie);
		return 0;
	}
	return (FMVHandle)(uintptr_t)movie;
}

int UpdateBinkFMV(FMVHandle aFmvHandle, int volume)
{
	if (aFmvHandle == 0)
		return 0;
	struct binkMovie *movie = (struct binkMovie *)(uintptr_t)aFmvHandle;
	movie->gain = VolumeToGain(volume);
	if (movie->alInited)
		alSourcef(movie->alSource, AL_GAIN, movie->gain);
	return BinkUpdateMovie(movie);
}

void CloseBinkFMV(FMVHandle aFmvHandle)
{
	if (aFmvHandle == 0)
		return;
	struct binkMovie *movie = (struct binkMovie *)(uintptr_t)aFmvHandle;
	BinkReleaseMovie(movie);
	free(movie);
}

char *GetBinkFMVImage(FMVHandle aFmvHandle)
{
	if (aFmvHandle == 0)
		return 0;
	struct binkMovie *movie = (struct binkMovie *)(uintptr_t)aFmvHandle;
	return movie->videoHasImage ? (char *)movie->videoScaleData[0] : 0;
}
