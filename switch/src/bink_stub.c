/* [Claude 16/12/2026] Stub TEMPORARIO do video (Bink/FMV) para o Switch.
 *
 * O src/bink.c usa a API do FFmpeg de 2019 (avpicture_*, avcodec_decode_video2, av_register_all...),
 * removida no FFmpeg 7.1 do portlibs atual. Enquanto o bink.c nao e modernizado (tarefa do Codex),
 * este arquivo implementa a mesma interface de bink.h sem decodificar nada: os videos de abertura e
 * de fundo de menu sao simplesmente pulados. Nao afeta o jogo em si.
 *
 * Usar o codigo real: make -f Makefile.libnx NO_FMV=0
 */
#include "fixer.h"
#include "bink.h"

BOOL BinkSys_Init()
{
	return TRUE;
}

void BinkSys_Release()
{
}

/* intro/outro */
void PlayBinkedFMV(char *filenamePtr, int volume)
{
	(void)filenamePtr;
	(void)volume;
}

/* fundo do menu */
void StartMenuBackgroundBink()
{
}

int PlayMenuBackgroundBink()
{
	return 0;
}

void EndMenuBackgroundBink()
{
}

/* musica em Bink */
int StartMusicBink(char *filenamePtr, BOOL looping)
{
	(void)filenamePtr;
	(void)looping;
	return 0;
}

int PlayMusicBink(int volume)
{
	(void)volume;
	return 0;
}

void EndMusicBink()
{
}

/* FMV dentro do jogo (telas de video nas fases) */
FMVHandle CreateBinkFMV(char *filenamePtr)
{
	(void)filenamePtr;
	return 0;
}

int UpdateBinkFMV(FMVHandle aFmvHandle, int volume)
{
	(void)aFmvHandle;
	(void)volume;
	return 0;
}

void CloseBinkFMV(FMVHandle aFmvHandle)
{
	(void)aFmvHandle;
}

char *GetBinkFMVImage(FMVHandle aFmvHandle)
{
	(void)aFmvHandle;
	return 0;
}
