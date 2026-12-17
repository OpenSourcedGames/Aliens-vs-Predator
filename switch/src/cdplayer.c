#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SDL.h"

#include "fixer.h"
#include "win95/cd_player.h"
#include "cdplayer.h"

/* cd_player.cpp */
int CDPlayerVolume;

#if SDL_MAJOR_VERSION < 2
static int HaveCDROM = 0;
static SDL_CD *cdrom = NULL;

/* ** */

void CheckCDVolume()
{
/*
	fprintf(stderr, "CheckCDVolume()\n");
*/
}

/* ** */

void CDDA_Start()
{
/*
	fprintf(stderr, "CDDA_Start()\n");
*/

	int numdrives;
	
	if (!HaveCDROM) {
		HaveCDROM = 1;
		SDL_InitSubSystem(SDL_INIT_CDROM);
	}
	
	if (cdrom != NULL)
		CDDA_End();
	
	numdrives = SDL_CDNumDrives();
	
	if (numdrives == 0)
		return;
	
	cdrom = SDL_CDOpen(0);
}

void CDDA_End()
{
/*
	fprintf(stderr, "CDDA_End()\n");
*/

	if (cdrom != NULL) {
		CDDA_Stop();
		
		SDL_CDClose(cdrom);
	}
	
	cdrom = NULL;
}

void CDDA_ChangeVolume(int volume)
{
	fprintf(stderr, "CDDA_ChangeVolume(%d)\n", volume);
}

int CDDA_CheckNumberOfTracks()
{
/*
	fprintf(stderr, "CDDA_CheckNumberOfTracks()\n");
*/

	if (cdrom == NULL)
		return 0;
			
	return cdrom->numtracks;
}

int CDDA_IsOn()
{
/*
	fprintf(stderr, "CDDA_IsOn()\n");
*/	
	return (cdrom != NULL);
}

int CDDA_IsPlaying()
{
/*
	fprintf(stderr, "CDDA_IsPlaying()\n");
*/	
	if (cdrom == NULL)
		return 0;

	return (SDL_CDStatus(cdrom) == CD_PLAYING);
}

void CDDA_Play(int CDDATrack)
{
/*
	fprintf(stderr, "CDDA_Play(%d)\n", CDDATrack);
*/
	if (cdrom == NULL)
		return;
		
	if (CD_INDRIVE(SDL_CDStatus(cdrom))) {
		int track = CDDATrack - 1;
		int i;
		
		if (cdrom->numtracks == 0)
			return;
		
		track %= cdrom->numtracks;
		
		for (i = 0; i < cdrom->numtracks; i++) {
			if (cdrom->track[track].type == SDL_AUDIO_TRACK) {
				SDL_CDPlayTracks(cdrom, track, 0, 1, 0);
				return;
			}
			
			track++;
			track %= cdrom->numtracks;			
		}
	}
}

void CDDA_PlayLoop(int CDDATrack)
{
	fprintf(stderr, "CDDA_PlayLoop(%d)\n", CDDATrack);
	
	/* can't loop with SDL without a thread, so just play the track */
	CDDA_Play(CDDATrack);
}

void CDDA_Stop()
{
/*
	fprintf(stderr, "CDDA_Stop()\n");
*/
	if (cdrom == NULL)
		return;
	
	if (CD_INDRIVE(SDL_CDStatus(cdrom)))
		SDL_CDStop(cdrom);	
}

void CDDA_SwitchOn()
{
/*
	fprintf(stderr, "CDDA_SwitchOn()\n");
*/	
}

#elif defined(__SWITCH__)

/* [Claude 16/12/2026] Musica das fases no Switch.
 * O jogo pede "faixas de CD" (CD Tracks.txt: 1..15). Na versao Classic da Steam essas faixas sao
 * os arquivos FMVs/NN Nome.bik ("01 Marine Music 1.bik" ... "15 Earthbound.bik"), tocados aqui
 * pelo decodificador Bink. O SDL2 nao tem CD-ROM, entao o port original ficava sem musica. */
#include <dirent.h>
#include <strings.h>
#include "diag.h"
#include "bink.h"

extern char *GetGameFilePath(const char *filename);

static int CDDAOn = 1;
static int CDDAPlaying = 0;
static int CDDAVolume = CDDA_VOLUME_DEFAULT;
static int CDDATrackNow = 0;

static int FindTrackFile(int track, char *out, size_t outSize)
{
	char prefix[8];
	char *dirPath = GetGameFilePath("fmvs");
	DIR *dir = opendir(dirPath);
	int found = 0;

	snprintf(prefix, sizeof(prefix), "%02d ", track);
	if (dir != NULL) {
		struct dirent *e;
		while ((e = readdir(dir)) != NULL) {
			size_t n = strlen(e->d_name);
			if (strncmp(e->d_name, prefix, 3) == 0 && n > 4 && strcasecmp(e->d_name + n - 4, ".bik") == 0) {
				snprintf(out, outSize, "fmvs/%s", e->d_name);
				found = 1;
				break;
			}
		}
		closedir(dir);
	}
	if (!found)
		avp_diag("musica: faixa %d nao encontrada em %s", track, dirPath);
	free(dirPath);
	return found;
}

static void PlayTrack(int track, int loop)
{
	char file[256];

	static int failures = 0;

	CDDA_Stop();
	if (!CDDAOn || track <= 0)
		return;
	if (FindTrackFile(track, file, sizeof(file)) && StartMusicBink(file, loop ? TRUE : FALSE)) {
		CDDAPlaying = 1;
		CDDATrackNow = track;
		failures = 0;
		avp_diag("musica: tocando faixa %d (%s)%s", track, file, loop ? " em repeticao" : "");
		return;
	}
	/* O jogo pede outra faixa a cada quadro enquanto nada toca: depois de 10 falhas seguidas
	 * desliga a musica em vez de tentar abrir arquivos sem parar. */
	if (++failures >= 10) {
		avp_diag("musica: 10 faixas seguidas falharam, musica desligada nesta sessao");
		CDDAOn = 0;
	}
}

void CheckCDVolume()
{
}

void CDDA_Start()
{
	CDDAOn = 1;
}

void CDDA_End()
{
	CDDA_Stop();
}

void CDDA_ChangeVolume(int volume)
{
	if (volume >= CDDA_VOLUME_MIN && volume <= CDDA_VOLUME_MAX)
		CDDAVolume = volume;
}

int CDDA_CheckNumberOfTracks()
{
	return 15;
}

int CDDA_IsOn()
{
	return CDDAOn;
}

int CDDA_IsPlaying()
{
	return CDDAPlaying;
}

void CDDA_Play(int CDDATrack)
{
	PlayTrack(CDDATrack, 0);
}

void CDDA_PlayLoop(int CDDATrack)
{
	PlayTrack(CDDATrack, 1);
}

void CDDA_Stop()
{
	if (CDDAPlaying)
		EndMusicBink();
	CDDAPlaying = 0;
}

void CDDA_SwitchOn()
{
	CDDAOn = 1;
}

/* Chamado a cada quadro pelo laco do jogo: alimenta o audio e marca o fim da faixa, para que
 * CheckCDAndChooseTrackIfNeeded escolha a proxima. */
void CDDA_Management()
{
	if (CDDAPlaying && !PlayMusicBink(CDDAVolume)) {
		avp_diag("musica: fim da faixa %d", CDDATrackNow);
		EndMusicBink();
		CDDAPlaying = 0;
	}
}

#else

// What's a CD?

void CheckCDVolume()
{
}

/* ** */

void CDDA_Start()
{
}

void CDDA_End()
{
}

void CDDA_ChangeVolume(int volume)
{
}

int CDDA_CheckNumberOfTracks()
{
	return 0;
}

int CDDA_IsOn()
{
	return 0;
}

int CDDA_IsPlaying()
{
	return 0;
}

void CDDA_Play(int CDDATrack)
{
}

void CDDA_PlayLoop(int CDDATrack)
{
}

void CDDA_Stop()
{
}

void CDDA_SwitchOn()
{
}

#endif
