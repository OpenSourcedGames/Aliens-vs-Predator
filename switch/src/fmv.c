/* KJL 15:25:20 8/16/97
 *
 * smacker.c - functions to handle FMV playback
 *
 */
#include "3dc.h"
#include "module.h"
#include "inline.h"
#include "stratdef.h"
#include "gamedef.h"
#include "fmv.h"
#include "avp_menus.h"
#include "avp_userprofile.h"
#include "oglfunc.h" // move this into opengl.c

#define UseLocalAssert 1
#include "ourasert.h"
#include "cheatmodes.h"
#include "bink.h"
#include "diag.h"

extern char *GetGameFilePath(const char *filename);

int VolumeOfNearestVideoScreen;
int PanningOfNearestVideoScreen;

extern char *ScreenBuffer;
extern int GotAnyKey;
extern void DirectReadKeyboard(void);
extern IMAGEHEADER ImageHeaderArray[];
#if MaxImageGroups>1
extern int NumImagesArray[];
#else
extern int NumImages;
#endif

//void PlayFMV(char *filenamePtr);

void FindLightingValueFromFMV(unsigned short *bufferPtr);
void FindLightingValuesFromTriggeredFMV(unsigned char *bufferPtr, FMVTEXTURE *ftPtr);

int SmackerSoundVolume=ONE_FIXED/512;
int MoviesAreActive;
int IntroOutroMoviesAreActive=1;

int FmvColourRed;
int FmvColourGreen;
int FmvColourBlue;

void ReleaseFMVTexture(FMVTEXTURE *ftPtr);


/* KJL 12:45:23 10/08/98 - FMVTEXTURE stuff */
#define MAX_NO_FMVTEXTURES 10
FMVTEXTURE FMVTexture[MAX_NO_FMVTEXTURES];
int NumberOfFMVTextures;

void ScanImagesForFMVs(void)
{
	
	extern void SetupFMVTexture(FMVTEXTURE *ftPtr);
	int i;
	IMAGEHEADER *ihPtr;
	NumberOfFMVTextures=0;

	#if MaxImageGroups>1
	for (j=0; j<MaxImageGroups; j++)
	{
		if (NumImagesArray[j])
		{
			ihPtr = &ImageHeaderArray[j*MaxImages];
			for (i = 0; i<NumImagesArray[j]; i++, ihPtr++)
			{
	#else
	{
		if(NumImages)
		{
			ihPtr = &ImageHeaderArray[0];
			for (i = 0; i<NumImages; i++, ihPtr++)
			{
	#endif
				char *strPtr;
				if((strPtr = strstr(ihPtr->ImageName,"FMVs")))
				{
					char filename[30];
					{
						char *filenamePtr = filename;
						do
						{
							*filenamePtr++ = *strPtr;
						}
						while(*strPtr++!='.');

						*filenamePtr++='s';
						*filenamePtr++='m';
						*filenamePtr++='k';
						*filenamePtr=0;
					}
					
					//if (smackHandle)
					//{
					//	FMVTexture[NumberOfFMVTextures].IsTriggeredPlotFMV = 0;
					//}
					//else
					{
						FMVTexture[NumberOfFMVTextures].IsTriggeredPlotFMV = 1;
					}

					{
						//FMVTexture[NumberOfFMVTextures].SmackHandle = smackHandle;
						FMVTexture[NumberOfFMVTextures].ImagePtr = ihPtr;
						FMVTexture[NumberOfFMVTextures].StaticImageDrawn=0;
						SetupFMVTexture(&FMVTexture[NumberOfFMVTextures]);
						NumberOfFMVTextures++;
						
						if (NumberOfFMVTextures == MAX_NO_FMVTEXTURES)
						{
							break;
						}
					}
				}
			}		
		}
	}


}

void UpdateAllFMVTextures(void)
{	
	extern void UpdateFMVTexture(FMVTEXTURE *ftPtr);
	int i = NumberOfFMVTextures;

	while(i--)
	{
		UpdateFMVTexture(&FMVTexture[i]);
	}

}

void ReleaseAllFMVTextures(void)
{	
	extern void UpdateFMVTexture(FMVTEXTURE *ftPtr);
	int i = NumberOfFMVTextures;

	while(i--)
	{
		ReleaseFMVTexture(&FMVTexture[i]);
	}

}


int NextFMVTextureFrame(FMVTEXTURE *ftPtr, void *bufferPtr)
{
	int w = 128;
	
	if (!ftPtr->StaticImageDrawn)
	{
		int i = w*96/4;
		unsigned int seed = FastRandom();
		int *ptr = (int*)bufferPtr;
		do
		{
			seed = ((seed*1664525)+1013904223);
			*ptr++ = seed;
		}
		while(--i);
		ftPtr->StaticImageDrawn=1;
	}
	FindLightingValuesFromTriggeredFMV((unsigned char*)bufferPtr,ftPtr);
	return 1;

}

void UpdateFMVTexturePalette(FMVTEXTURE *ftPtr)
{
	//unsigned char *c;
	int i;
	//
	//if (MoviesAreActive && ftPtr->SmackHandle)
	//{
	//}
	//else
	{
	  	{
			unsigned int seed = FastRandom();
			for(i=0;i<256;i++)
			{   
				int l = (seed&(seed>>24)&(seed>>16));
				seed = ((seed*1664525)+1013904223);
				ftPtr->SrcPalette[i].peRed=l;
				ftPtr->SrcPalette[i].peGreen=l;
		   		ftPtr->SrcPalette[i].peBlue=l;
		 	}	
		}
	}
}

/* [Claude 17/12/2026] Volume da tela de video mais proxima, portado de win95/smacker.c do PC.
 * Devolve de 0 a ONE_FIXED (0 se nenhuma tela estiver a menos de ONE_FIXED de distancia). */
int GetVolumeOfNearestVideoScreen(void)
{
	extern VIEWDESCRIPTORBLOCK *Global_VDB_Ptr;
	extern int NumActiveBlocks;
	extern DISPLAYBLOCK *ActiveBlockList[];
	extern char LevelName[];
	int numberOfObjects = NumActiveBlocks;
	int leastDistanceRecorded = 0x7fffffff;

	VolumeOfNearestVideoScreen = 0;
	if (!_stricmp(LevelName, "invasion_a"))
		VolumeOfNearestVideoScreen = ONE_FIXED;

	while (numberOfObjects)
	{
		DISPLAYBLOCK *objectPtr = ActiveBlockList[--numberOfObjects];
		STRATEGYBLOCK *sbPtr = objectPtr->ObStrategyBlock;
		if (sbPtr && sbPtr->I_SBtype == I_BehaviourVideoScreen)
		{
			VECTORCH disp;
			int dist;
			disp.vx = objectPtr->ObWorld.vx - Global_VDB_Ptr->VDB_World.vx;
			disp.vy = objectPtr->ObWorld.vy - Global_VDB_Ptr->VDB_World.vy;
			disp.vz = objectPtr->ObWorld.vz - Global_VDB_Ptr->VDB_World.vz;
			dist = Approximate3dMagnitude(&disp);
			if (dist < leastDistanceRecorded && dist < ONE_FIXED)
			{
				leastDistanceRecorded = dist;
				VolumeOfNearestVideoScreen = ONE_FIXED + 1024 - dist/2;
				if (VolumeOfNearestVideoScreen > ONE_FIXED) VolumeOfNearestVideoScreen = ONE_FIXED;
			}
		}
	}
	return VolumeOfNearestVideoScreen;
}

/* [Claude 17/12/2026] Mensagens em video nos monitores das fases (FMVs/messageNN.smk), como a fala
 * do comandante no inicio da Derelict. Neste port a funcao estava toda comentada: os monitores so
 * mostravam estatica e a fala nunca tocava. O video sai pelo bink.c em 128x96 RGB; o audio sai so
 * pela primeira tela, para a fala nao tocar duplicada. */
extern void StartTriggerPlotFMV(int number)
{
	char buffer[40];
	int i = NumberOfFMVTextures;

	/* [Claude 17/12/2026] as saidas silenciosas agora vao para o log: a fala do comandante sumiu
	 * porque "In-game Movies" estava desligado no perfil, e o log nao dizia nada */
	if (CheatMode_Active != CHEATMODE_NONACTIVE) {
		avp_diag("fmv: mensagem %d ignorada (trapaca ativa)", number);
		return;
	}
	if (!MoviesAreActive) {
		avp_diag("fmv: mensagem %d ignorada (In-game Movies desligado nas opcoes)", number);
		return;
	}

	sprintf(buffer, "fmvs/message%d.smk", number);
	{
		char *path = GetGameFilePath(buffer);
		FILE *file = fopen(path, "rb");
		free(path);
		if (!file)
		{
			avp_diag("fmv: mensagem %d nao encontrada (%s)", number, buffer);
			return;
		}
		fclose(file);
	}

	while (i--)
	{
		if (FMVTexture[i].IsTriggeredPlotFMV)
		{
			if (FMVTexture[i].BinkHandle)
				CloseBinkFMV((FMVHandle)FMVTexture[i].BinkHandle);
			FMVTexture[i].BinkHandle = (uintptr_t)CreateBinkFMV(buffer);
			FMVTexture[i].MessageNumber = number;
		}
	}
	avp_diag("fmv: mensagem %d iniciada em %d tela(s)", number, NumberOfFMVTextures);
	return;

	//int i = NumberOfFMVTextures;
	//char buffer[25];
	//
	//if (CheatMode_Active != CHEATMODE_NONACTIVE) return;
	//
	//sprintf(buffer,"FMVs//message%d.smk",number);
	//{
	//	FILE* file=fopen(buffer,"rb");
	//	if(!file)
	//	{
	//		return;
	//	}
	//	fclose(file);
	//}
	//while(i--)
	//{
	//	if (FMVTexture[i].IsTriggeredPlotFMV)
	//	{
	//		FMVTexture[i].MessageNumber = number;
	//	}
	//}
}

extern void StartFMVAtFrame(int number, int frame)
{
}

extern void GetFMVInformation(int *messageNumberPtr, int *frameNumberPtr)
{
	//int i = NumberOfFMVTextures;
	//
	//while(i--)
	//{
	//	if (FMVTexture[i].IsTriggeredPlotFMV)
	//	{
	//		if(FMVTexture[i].SmackHandle)
	//		{
	//			*messageNumberPtr = FMVTexture[i].MessageNumber;
	//			*frameNumberPtr = 0;
	//			return;
	//		}
	//	}
	//}

	*messageNumberPtr = 0;
	*frameNumberPtr = 0;
}


extern void InitialiseTriggeredFMVs(void)
{
	//int i = NumberOfFMVTextures;
	//while(i--)
	//{
	//	if (FMVTexture[i].IsTriggeredPlotFMV)
	//	{
	//		if(FMVTexture[i].SmackHandle)
	//		{
	//			FMVTexture[i].MessageNumber = 0;
	//		}
	//
	//		FMVTexture[i].SmackHandle = 0;
	//	}
	//}
}

void FindLightingValuesFromTriggeredFMV(unsigned char *bufferPtr, FMVTEXTURE *ftPtr)
{
	unsigned int totalRed=0;
	unsigned int totalBlue=0;
	unsigned int totalGreen=0;
	
	int pixels = 128*96;//64*48;//256*192;
	do
	{
		unsigned char source = (*bufferPtr++);
		totalBlue += ftPtr->SrcPalette[source].peBlue;
		totalGreen += ftPtr->SrcPalette[source].peGreen;
		totalRed += ftPtr->SrcPalette[source].peRed; 
	}
	while(--pixels);

	FmvColourRed = totalRed/48*16;
	FmvColourGreen = totalGreen/48*16;
	FmvColourBlue = totalBlue/48*16;

}

void SetupFMVTexture(FMVTEXTURE *ftPtr)
{
	if (ftPtr->PalettedBuf == NULL)
	{
		ftPtr->PalettedBuf = (unsigned char*) calloc(1, 128*128+128*128*4);
	}
	
	if (ftPtr->RGBBuf == NULL)
	{
		if (ftPtr->PalettedBuf == NULL)
		{
			return;
		}
		
		ftPtr->RGBBuf = &ftPtr->PalettedBuf[128*128];
	}

	pglBindTexture(GL_TEXTURE_2D, ftPtr->ImagePtr->D3DTexture->id);	
	pglTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 128, 128, GL_RGBA, GL_UNSIGNED_BYTE, &ftPtr->RGBBuf[0]);
	if (pglGenerateMipmap) pglGenerateMipmap(GL_TEXTURE_2D);

}

void UpdateFMVTexture(FMVTEXTURE *ftPtr)
{
	unsigned char *srcPtr;
	unsigned char *dstPtr;
	
	int pixels = 128*96;//64*48;//256*192;

	if (ftPtr->PalettedBuf == NULL || ftPtr->RGBBuf == NULL)
		return;

	/* [Claude 17/12/2026] mensagem em video tocando nesta tela */
	if (ftPtr->BinkHandle)
	{
		int index = (int)(ftPtr - FMVTexture);
		int hasAudio = 1, i, alive, volume = 0;
		unsigned char *img;

		for (i = 0; i < index; i++)
			if (FMVTexture[i].BinkHandle) hasAudio = 0;
		if (hasAudio)
			volume = MUL_FIXED(127, GetVolumeOfNearestVideoScreen());

		alive = UpdateBinkFMV((FMVHandle)ftPtr->BinkHandle, volume);
		img = (unsigned char *)GetBinkFMVImage((FMVHandle)ftPtr->BinkHandle);
		if (img)
		{
			unsigned int totalRed = 0, totalGreen = 0, totalBlue = 0;
			unsigned char *s = img;
			dstPtr = &ftPtr->RGBBuf[0];
			do
			{
				dstPtr[0] = s[0]; dstPtr[1] = s[1]; dstPtr[2] = s[2]; dstPtr[3] = 255;
				totalRed += s[0]; totalGreen += s[1]; totalBlue += s[2];
				s += 3; dstPtr += 4;
			} while (--pixels);
			FmvColourRed = totalRed/48*16;
			FmvColourGreen = totalGreen/48*16;
			FmvColourBlue = totalBlue/48*16;

			pglBindTexture(GL_TEXTURE_2D, ftPtr->ImagePtr->D3DTexture->id);
			pglTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 128, 96, GL_RGBA, GL_UNSIGNED_BYTE, &ftPtr->RGBBuf[0]);
			if (pglGenerateMipmap) pglGenerateMipmap(GL_TEXTURE_2D);
		}
		if (!alive)
		{
			CloseBinkFMV((FMVHandle)ftPtr->BinkHandle);
			ftPtr->BinkHandle = 0;
			ftPtr->MessageNumber = 0;
			ftPtr->StaticImageDrawn = 0;
		}
		return;
	}

	// get the next frame into the paletted buffer
	if (!NextFMVTextureFrame(ftPtr, &ftPtr->PalettedBuf[0]))
	{
		return;
	}
	
	// update the texture palette
	UpdateFMVTexturePalette(ftPtr);
	
	srcPtr = &ftPtr->PalettedBuf[0];
	dstPtr = &ftPtr->RGBBuf[0];
	
	// not using paletted textures, so convert to rgb manually
	do
	{
		unsigned char source = (*srcPtr++);
		dstPtr[0] = ftPtr->SrcPalette[source].peRed;
		dstPtr[1] = ftPtr->SrcPalette[source].peGreen;
		dstPtr[2] = ftPtr->SrcPalette[source].peBlue;
		dstPtr[3] = 255;
		
		dstPtr += 4;
	} while(--pixels);
	
//#warning move this into opengl.c
	// update the opengl texture
	pglBindTexture(GL_TEXTURE_2D, ftPtr->ImagePtr->D3DTexture->id);
	
	pglTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 128, 96, GL_RGBA, GL_UNSIGNED_BYTE, &ftPtr->RGBBuf[0]);

	// if using mipmaps, they will need to be updated now
	if (pglGenerateMipmap) pglGenerateMipmap(GL_TEXTURE_2D);
}

void ReleaseFMVTexture(FMVTEXTURE *ftPtr)
{
	ftPtr->MessageNumber = 0;

	if (ftPtr->BinkHandle)
	{
		CloseBinkFMV((FMVHandle)ftPtr->BinkHandle);
		ftPtr->BinkHandle = 0;
	}

	//if (FMVTexture[i].SrcTexture)
	//{
	//	ReleaseD3DTexture(FMVTexture[i].SrcTexture);
	//	FMVTexture[i].SrcTexture=0;
	//}
	//if (FMVTexture[i].SrcSurface)
	//{
	//	ReleaseDDSurface(FMVTexture[i].SrcSurface);
	//	FMVTexture[i].SrcSurface=0;
	//}
	//if (FMVTexture[i].DestTexture)
	//{	
	//	ReleaseD3DTexture(FMVTexture[i].DestTexture);
	//	FMVTexture[i].DestTexture = 0;
	//}

	if (ftPtr->PalettedBuf != NULL)
	{
		free(ftPtr->PalettedBuf);
		ftPtr->PalettedBuf = NULL;
	}
	
	ftPtr->RGBBuf = NULL;
}
