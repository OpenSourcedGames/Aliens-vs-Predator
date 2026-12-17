#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "SDL.h"
#include "oglfunc.h"

#if !defined(_MSC_VER)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <getopt.h>
#endif

#include "fixer.h"

#include "3dc.h"
#include "platform.h"
#include "inline.h"
#include "gamedef.h"
#include "gameplat.h"
#include "ffstdio.h"
#include "vision.h"
#include "comp_shp.h"
#include "avp_envinfo.h"
#include "stratdef.h"
#include "bh_types.h"
#include "avp_userprofile.h"
#include "pldnet.h"
#include "cdtrackselection.h"
#include "gammacontrol.h"
#include "opengl.h"
#include "avp_menus.h"
#include "avp_mp_config.h"
#include "npcsetup.h"
#include "cdplayer.h"
#include "hud.h"
#include "player.h"
#include "mempool.h"
#include "avpview.h"
#include "consbind.hpp"
#include "progress_bar.h"
#include "scrshot.hpp"
#include "version.h"
#include "fmv.h"
#include "diag.h" /* [Claude 16/12/2026] log de diagnostico no SD */

#if EMSCRIPTEN
#include <emscripten.h>
#endif

#if defined(__IPHONEOS__) || defined(__ANDROID__) || defined(__SWITCH__)
#define FIXED_WINDOW_SIZE 1
#endif

#if defined(__IPHONEOS__) || defined(__ANDROID__) || defined(__SWITCH__)
#define USE_OPENGL_ES 1
#endif

#warning WINDOW_SIZE_DEBUG is on in all builds
#if 1 //!defined(NDEBUG)
#define WINDOW_SIZE_DEBUG
#endif

static void main_loop(void);

void RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_CHAR(char Ch);
void RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(int wParam);

static int SDLCALL SDLEventFilter(void* userData, SDL_Event* event);

char LevelName[] = {"predbit6\0QuiteALongNameActually"}; /* the real way to load levels */

int DebouncedGotAnyKey;
unsigned char DebouncedKeyboardInput[MAX_NUMBER_OF_INPUT_KEYS];
int GotJoystick;
int GotMouse;
int JoystickEnabled;
int MouseVelX;
int MouseVelY;

extern int ScanDrawMode;
extern SCREENDESCRIPTORBLOCK ScreenDescriptorBlock;
extern unsigned char KeyboardInput[MAX_NUMBER_OF_INPUT_KEYS];
extern unsigned char GotAnyKey;
extern int NormalFrameTime;

SDL_Window *window;
SDL_GLContext context;
SDL_Surface *surface;

SDL_Joystick *joy;
JOYINFOEX JoystickData;
JOYCAPS JoystickCaps;

static int main_loop_state = 0;

// Window configuration and state
static int WindowWidth;
static int WindowHeight;
static int ViewportWidth;
static int ViewportHeight;
static int DrawableWidth;
static int DrawableHeight;

enum RENDERING_MODE {
	RENDERING_MODE_SOFTWARE,
	RENDERING_MODE_OPENGL
};

enum RENDERING_MODE RenderingMode;

#if defined(FIXED_WINDOW_SIZE)
static int WantFullscreen = 1;
static int WantFullscreenToggle = 0;
static int WantResolutionChange = 0;
static int WantMouseGrab = 1;
#else
static int WantFullscreen = 0;
static int WantFullscreenToggle = 1;
static int WantResolutionChange = 1;
static int WantMouseGrab = 0;
#endif

// Additional configuration
int WantSound = 1;
static int WantCDRom = 0;
static int WantJoystick = 1;

static GLuint FullscreenTexture;
static GLsizei FullscreenTextureWidth;
static GLsizei FullscreenTextureHeight;

static GLuint FullscreenArrayBuffer;
static GLuint FullscreenElementArrayBuffer;

static GLuint FramebufferTexture;
static GLsizei FramebufferTextureWidth;
static GLsizei FramebufferTextureHeight;
static GLuint FramebufferObject;
static GLuint FramebufferDepthObject;

#if defined(__SWITCH__)
/* [Claude 17/12/2026] Modo grafico escolhido pelo jogador em Audio/Visual Options (menu principal e
 * pausa): 0 = Performance (supersampling 1,5x), 1 = Voodoo 3 3000 Mode (2x e halo das luzes, o visual Voodoo completo,
 * mais pesado na GPU). Gravado em sdmc:/switch/avp/modo_grafico.txt. A troca vale no quadro
 * seguinte, sem recarregar a fase (AvpApplyGraphicsMode, chamado na troca de quadros). */
int AvP_GraphicsMode = 0;
static int AvpGraphicsModeApplied = -1;
static int FramebufferBaseWidth, FramebufferBaseHeight; /* tela, sem supersampling */
static int FramebufferMaxSize;

#define AVP_GRAPHICSMODE_FILE "sdmc:/switch/avp/modo_grafico.txt"

static void AvpLoadGraphicsMode(void)
{
	static int loaded = 0;
	FILE *f;
	int v;
	if (loaded)
		return; /* so uma vez: depois vale o que o jogador escolher no menu */
	loaded = 1;
	AvP_GraphicsMode = 0;
	f = fopen(AVP_GRAPHICSMODE_FILE, "r");
	if (f) {
		if (fscanf(f, "%d", &v) == 1 && (v == 0 || v == 1))
			AvP_GraphicsMode = v;
		fclose(f);
	}
}

static void AvpSaveGraphicsMode(void)
{
	FILE *f = fopen(AVP_GRAPHICSMODE_FILE, "w");
	if (f) {
		fprintf(f, "%d\n", AvP_GraphicsMode);
		fclose(f);
	}
}

/* Fator de supersampling do modo. sdmc:/switch/avp/supersample.txt (1 a 2), se existir, troca o
 * fator do modo Performance (ajuste avancado, como na v0.1.0-beta). */
static float AvpGraphicsModeScale(int mode)
{
	float ss = 1.5f;
	if (mode == 1)
		return 2.0f;
	{
		FILE *ssf = fopen("sdmc:/switch/avp/supersample.txt", "r");
		if (ssf) {
			float v;
			if (fscanf(ssf, "%f", &v) == 1 && v >= 1.0f && v <= 2.0f) ss = v;
			fclose(ssf);
		}
	}
	return ss;
}

/* Halo das luzes: so no Voodoo 3 3000 Mode, no fim do desenho do cenario (avpview.c). */
void AvpVoodooHaloFrame(void)
{
	extern void D3D_VoodooHalo(unsigned int mainFbo, unsigned int mainTex, int w, int h);
	if (AvP_GraphicsMode != 1 || AvpGraphicsModeApplied != 1 || RenderingMode != RENDERING_MODE_OPENGL)
		return;
	D3D_VoodooHalo(FramebufferObject, FramebufferTexture, FramebufferTextureWidth, FramebufferTextureHeight);
}

/* (Re)aloca a imagem interna e o z-buffer no tamanho do modo atual. Chamar fora de um quadro. */
static void AvpApplyGraphicsMode(void)
{
	float ss;

	if (AvpGraphicsModeApplied == AvP_GraphicsMode || FramebufferBaseWidth <= 0)
		return;

	ss = AvpGraphicsModeScale(AvP_GraphicsMode);
	FramebufferTextureWidth = ((int)(FramebufferBaseWidth * ss)) & ~1;
	FramebufferTextureHeight = ((int)(FramebufferBaseHeight * ss)) & ~1;
	if (FramebufferMaxSize > 0) {
		if (FramebufferTextureWidth > FramebufferMaxSize) FramebufferTextureWidth = FramebufferMaxSize;
		if (FramebufferTextureHeight > FramebufferMaxSize) FramebufferTextureHeight = FramebufferMaxSize;
	}

	if (AvpGraphicsModeApplied >= 0) {
		/* troca depois da primeira alocacao: realoca no lugar (os objetos GL continuam os mesmos)
		 * e devolve as ligacoes anteriores, que o opengl.c guarda em cache */
		GLint prevTex = 0, prevRb = 0;
		pglGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
		pglGetIntegerv(GL_RENDERBUFFER_BINDING, &prevRb);
		pglBindTexture(GL_TEXTURE_2D, FramebufferTexture);
		pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, FramebufferTextureWidth, FramebufferTextureHeight, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
		pglBindTexture(GL_TEXTURE_2D, (GLuint)prevTex);
		pglBindRenderbuffer(GL_RENDERBUFFER, FramebufferDepthObject);
		pglRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, FramebufferTextureWidth, FramebufferTextureHeight);
		pglBindRenderbuffer(GL_RENDERBUFFER, (GLuint)prevRb);
		AvpSaveGraphicsMode();
	}

	avp_diag("video: modo %s, tela %dx%d, desenho interno %dx%d (supersampling %.2fx)",
	         AvP_GraphicsMode ? "Voodoo 3 3000 Mode" : "Performance",
	         FramebufferBaseWidth, FramebufferBaseHeight,
	         FramebufferTextureWidth, FramebufferTextureHeight, ss);
	AvpGraphicsModeApplied = AvP_GraphicsMode;
}
#endif

/* originally was "/usr/lib/libGL.so.1:/usr/lib/tls/libGL.so.1:/usr/X11R6/lib/libGL.so" */
static const char * opengl_library = NULL;

/* ** */

static void IngameKeyboardInput_ClearBuffer(void)
{
	// clear the keyboard state
	memset((void*) KeyboardInput, 0, MAX_NUMBER_OF_INPUT_KEYS);
	GotAnyKey = 0;
}

void DirectReadKeyboard()
{
}

void DirectReadMouse()
{
}

void ReadJoysticks()
{
	int axes, balls, hats;
	Uint8 hat;
	
	JoystickData.dwXpos = 0;
	JoystickData.dwYpos = 0;
	JoystickData.dw2Xpos = 0;
	JoystickData.dw2Ypos = 0;
	JoystickData.dwRpos = 0;
	JoystickData.dwUpos = 0;
	JoystickData.dwVpos = 0;
	JoystickData.dwPOV = (DWORD) -1;	
	
	if (joy == NULL || !GotJoystick) {
		return;
	}

	SDL_JoystickUpdate();
	
	axes = SDL_JoystickNumAxes(joy);
	balls = SDL_JoystickNumBalls(joy);
	hats = SDL_JoystickNumHats(joy);
	
	if (axes > 0) {
		JoystickData.dwXpos = SDL_JoystickGetAxis(joy, 0) + 32768;
	}
	if (axes > 1) {
		JoystickData.dwYpos = SDL_JoystickGetAxis(joy, 1) + 32768;
	}
	if (axes > 2) {
		JoystickData.dw2Xpos = SDL_JoystickGetAxis(joy, 2) + 32768;
	}
	if (axes > 3) {
		JoystickData.dw2Ypos = SDL_JoystickGetAxis(joy, 3) + 32768;
	}
	
	if (hats > 0) {
		hat = SDL_JoystickGetHat(joy, 0);
		
		switch (hat) {
			default:
			case SDL_HAT_CENTERED:
				JoystickData.dwPOV = (DWORD) -1;
				break;
			case SDL_HAT_UP:
				JoystickData.dwPOV = 0;
				break;
			case SDL_HAT_RIGHT:
				JoystickData.dwPOV = 9000;
				break;
			case SDL_HAT_DOWN:
				JoystickData.dwPOV = 18000;
				break;
			case SDL_HAT_LEFT:
				JoystickData.dwPOV = 27000;
				break;
			case SDL_HAT_RIGHTUP:
				JoystickData.dwPOV = 4500;
				break;
			case SDL_HAT_RIGHTDOWN:
				JoystickData.dwPOV = 13500;
				break;
			case SDL_HAT_LEFTUP:
				JoystickData.dwPOV = 31500;
				break;
			case SDL_HAT_LEFTDOWN:
				JoystickData.dwPOV = 22500;
				break;
		}
	}
}

/* ** */

unsigned char *GetScreenShot24(int *width, int *height)
{
	unsigned char *buf;

	if (surface == NULL) {
		return NULL;
	}

	if (RenderingMode == RENDERING_MODE_OPENGL) {
		buf = (unsigned char *)malloc(DrawableWidth * DrawableHeight * 3);

		*width = DrawableWidth;
		*height = DrawableHeight;

		pglPixelStorei(GL_PACK_ALIGNMENT, 1);
		pglPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		pglReadPixels(0, 0, DrawableWidth, DrawableHeight, GL_RGB, GL_UNSIGNED_BYTE, buf);
	} else {
		buf = (unsigned char *)malloc(surface->w * surface->h * 3);

		unsigned char *ptrd;
		unsigned short int *ptrs;
		int x, y;
	
		if (SDL_MUSTLOCK(surface)) {
			if (SDL_LockSurface(surface) < 0) {
				free(buf);
				return NULL; /* ... */
			}
		}
		
		ptrd = buf;
		for (y = 0; y < surface->h; y++) {
			ptrs = (unsigned short *)(((unsigned char *)surface->pixels) + (surface->h-y-1)*surface->pitch);
			for (x = 0; x < surface->w; x++) {
				unsigned int c;
				
				c = *ptrs;
				ptrd[0] = (c & 0xF800)>>8;
				ptrd[1] = (c & 0x07E0)>>3;
				ptrd[2] = (c & 0x001F)<<3;
				
				ptrs++;
				ptrd += 3;
			}
		}
		
		*width = surface->w;
		*height = surface->h;

		if (SDL_MUSTLOCK(surface)) {
			SDL_UnlockSurface(surface);
		}
	}

#if 0
	Uint16 redtable[256], greentable[256], bluetable[256];
	
	if (SDL_GetGammaRamp(redtable, greentable, bluetable) != -1) {
		unsigned char *ptr;
		int i;
		
		ptr = buf;
		for (i = 0; i < surface->w*surface->h; i++) {
			ptr[i*3+0] = redtable[ptr[i*3+0]]>>8;
			ptr[i*3+1] = greentable[ptr[i*3+1]]>>8;
			ptr[i*3+2] = bluetable[ptr[i*3+2]]>>8;
			ptr += 3;
		}
	}
#endif

	return buf;
}

/* ** */

PROCESSORTYPES ReadProcessorType()
{
	return PType_PentiumMMX;
}

/* ** */

typedef struct VideoModeStruct
{
	int w;
	int h;
	int available;
} VideoModeStruct;
VideoModeStruct VideoModeList[] = {
	{ 	512, 	384,	0	},
	{	640,	480,	0	},
	{	800,	600,	0	},
	{	1024,	768,	0	},
	{	1152,	864,	0	},
	{	1280,   720,	0	},
	{	1280,	960,	0	},
	{	1280,	1024,	0	},
	{	1600,	1200,	0	},
	{	1920,	1080,	0	}
};

int CurrentVideoMode;
const int TotalVideoModes = sizeof(VideoModeList) / sizeof(VideoModeList[0]);

void LoadDeviceAndVideoModePreferences()
{
	FILE *fp;
	int mode;

#if defined(__SWITCH__)
	AvpLoadGraphicsMode(); /* [Claude 17/12/2026] modo grafico salvo, antes de qualquer menu */
	/* [Claude 16/12/2026] No Switch o padrao e a resolucao nativa da tela: 1280x720 no portatil e
	 * 1920x1080 no dock (o padrao antigo era 640x480 ampliado). Arquivo de preferencia proprio, para
	 * ignorar o AvP_TempVideo.cfg salvo pelas builds anteriores. */
	fp = OpenGameFile("AvP_SwitchVideo.cfg", FILEMODE_READONLY, FILETYPE_CONFIG);
	if (fp != NULL) {
		if (fscanf(fp, "%d", &mode) == 1 && mode >= 0 && mode < TotalVideoModes) {
			fclose(fp);
			CurrentVideoMode = mode;
			avp_diag("video: modo salvo %dx%d", VideoModeList[mode].w, VideoModeList[mode].h);
			return;
		}
		fclose(fp);
	}
	CurrentVideoMode = avp_switch_docked() ? 9 : 5; /* 1920x1080 : 1280x720 */
	avp_diag("video: padrao nativo %dx%d (%s)", VideoModeList[CurrentVideoMode].w,
	         VideoModeList[CurrentVideoMode].h, avp_switch_docked() ? "dock" : "portatil");
	return;
#endif

	fp = OpenGameFile("AvP_TempVideo.cfg", FILEMODE_READONLY, FILETYPE_CONFIG);
	
	if (fp != NULL) {
		// fullscreen mode (0=window,1=fullscreen,2=fullscreen desktop)
		// window width
		// window height
		// fullscreen width
		// fullscreen height
		// fullscreen desktop aspect ratio n
		// fullscreen desktop aspect ratio d
		// fullscreen desktop scale n
		// fullscreen desktop scale d
		// multisample number of samples (0/2/4)
	 	if (fscanf(fp, "%d", &mode) == 1) {
			fclose(fp);
		
			if (mode >= 0 && mode < TotalVideoModes && VideoModeList[mode].available) {
				CurrentVideoMode = mode;
				return;
			}
		} else {
			fclose(fp);
		}
	}
	
	/* No, or invalid, mode found */
	
	/* Try 640x480 first */
	if (VideoModeList[1].available) {
		CurrentVideoMode = 1;
	} else {
		int i;
		
		for (i = 0; i < TotalVideoModes; i++) {
			if (VideoModeList[i].available) {
				CurrentVideoMode = i;
				break;
			}
		}
	}
}

void SaveDeviceAndVideoModePreferences()
{
	FILE *fp;
	
#if defined(__SWITCH__)
	fp = OpenGameFile("AvP_SwitchVideo.cfg", FILEMODE_WRITEONLY, FILETYPE_CONFIG);
#else
	fp = OpenGameFile("AvP_TempVideo.cfg", FILEMODE_WRITEONLY, FILETYPE_CONFIG);
#endif
	if (fp != NULL) {
		fprintf(fp, "%d\n", CurrentVideoMode);
		fclose(fp);
	}
}

void PreviousVideoMode2()
{
	int cur = CurrentVideoMode;

	do {
		if (cur == 0)
			cur = TotalVideoModes;	
		cur--;
		if (cur == CurrentVideoMode)
			return;
	} while(!VideoModeList[cur].available);
	
	CurrentVideoMode = cur;
}

void NextVideoMode2()
{
	int cur = CurrentVideoMode;

	do {
		cur++;
		if (cur == TotalVideoModes)
			cur = 0;

		if (cur == CurrentVideoMode)
			return;
	} while(!VideoModeList[cur].available);
	
	CurrentVideoMode = cur;
}

char *GetVideoModeDescription2()
{
	return "SDL2";
}

char *GetVideoModeDescription3()
{
	static char buf[64];
	
	_snprintf(buf, 64, "%dx%d", VideoModeList[CurrentVideoMode].w, VideoModeList[CurrentVideoMode].h);

	return buf;
}

int InitSDL()
{
#if EMSCRIPTEN
	printf("Setting main loop...\n");
	emscripten_set_main_loop(main_loop, 0, 0);
#endif

	if (SDL_Init(SDL_INIT_VIDEO) < 0) {
		fprintf(stderr, "SDL Init failed: %s\n", SDL_GetError());
		exit(EXIT_FAILURE);
	}

	atexit(SDL_Quit);

	SDL_AddEventWatch(SDLEventFilter, NULL);

#if 0
	SDL_Rect **SDL_AvailableVideoModes;
	SDL_AvailableVideoModes = SDL_ListModes(NULL, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_OPENGL);
	if (SDL_AvailableVideoModes == NULL)
		return -1;
	
	if (SDL_AvailableVideoModes != (SDL_Rect **)-1) {
		int i, j, foundit;
		
		foundit = 0;
		for (i = 0; i < TotalVideoModes; i++) {
			SDL_Rect **modes = SDL_AvailableVideoModes;
			
			for (j = 0; modes[j]; j++) {
				if (modes[j]->w >= VideoModeList[i].w &&
				    modes[j]->h >= VideoModeList[i].h) {
					if (SDL_VideoModeOK(VideoModeList[i].w, VideoModeList[i].h, 16, SDL_FULLSCREEN | SDL_OPENGL)) {
						/* assume SDL isn't lying to us */
						VideoModeList[i].available = 1;
						
						foundit = 1;
					}
					break;
				}
			}			
		}		
		if (foundit == 0)
			return -1;
	} else {
		int i, foundit;
		
		foundit = 0;
		for (i = 0; i < TotalVideoModes; i++) {
			if (SDL_VideoModeOK(VideoModeList[i].w, VideoModeList[i].h, 16, SDL_FULLSCREEN | SDL_OPENGL)) {
				/* assume SDL isn't lying to us */
				VideoModeList[i].available = 1;
				
				foundit = 1;
			}
		}
		
		if (foundit == 0)
			return -1;
	}
#endif

{
	int i;
	
	for (i = 0; i < TotalVideoModes; i++) {
		//if (SDL_VideoModeOK(VideoModeList[i].w, VideoModeList[i].h, 16, SDL_FULLSCREEN | SDL_OPENGL)) {
			/* assume SDL isn't lying to us */
			VideoModeList[i].available = 1;
			
			//foundit = 1;
		//}
	}
}

	LoadDeviceAndVideoModePreferences();

	if (WantJoystick) {
		SDL_InitSubSystem(SDL_INIT_JOYSTICK);
		
		if (SDL_NumJoysticks() > 0) {
			/* TODO: make joystick number a configuration parameter */
			
			joy = SDL_JoystickOpen(0);
			if (joy) {
				GotJoystick = 1;
			}
			
			JoystickCaps.wCaps = 0; /* no rudder... ? */
			
			JoystickData.dwXpos = 0;
			JoystickData.dw2Xpos = 0;
			JoystickData.dwYpos = 0;
			JoystickData.dw2Ypos = 0;
			JoystickData.dwRpos = 0;
			JoystickData.dwUpos = 0;
			JoystickData.dwVpos = 0;
			JoystickData.dwPOV = (DWORD) -1;
		}
	}
	
	Uint32 rmask, gmask, bmask, amask;
	
	// pre-create the software surface in OpenGL RGBA order
	// menus.c assumes RGB565; possible to support both?
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
    rmask = 0xff000000;
    gmask = 0x00ff0000;
    bmask = 0x0000ff00;
    amask = 0x000000ff;
#else
    rmask = 0x0000f800;
    gmask = 0x000007e0;
    bmask = 0x0000001f;
    amask = 0x00000000;
#endif

	surface = SDL_CreateRGBSurface(0, 640, 480, 16, rmask, gmask, bmask, amask);
	if (surface == NULL) {
		return -1;
	}

	return 0;
}

#if defined(WINDOW_SIZE_DEBUG)
static void DumpVideoModeInfo(SDL_Window* w) {
	int numVideoDisplays;
	int displayIndex;
	int numDisplayModes;
	int modeIndex;
	const char* displayName;
	numVideoDisplays = SDL_GetNumVideoDisplays();
	if (numVideoDisplays > 0) {
		for (displayIndex = 0; displayIndex < numVideoDisplays; displayIndex++) {
			displayName = SDL_GetDisplayName(displayIndex);
			printf("%d: %s\n", displayIndex, displayName);
			
			SDL_Rect bounds;
			SDL_DisplayMode mode;
			
			if (SDL_GetDisplayBounds(displayIndex, &bounds) == 0) {
				printf("\tbounds: %4d,%4d,%4d,%4d\n",
					   bounds.x,
					   bounds.y,
					   bounds.w,
					   bounds.h);
			}
			
			if (SDL_GetDesktopDisplayMode(displayIndex, &mode) == 0) {
				printf("\tdesktop: %08x,%4d,%4d,%d\n",
					   mode.format,
					   mode.w,
					   mode.h,
					   mode.refresh_rate);
			}
			
			if (SDL_GetCurrentDisplayMode(displayIndex, &mode) == 0) {
				printf("\tcurrent: %08x,%4d,%4d,%d\n",
					   mode.format,
					   mode.w,
					   mode.h,
					   mode.refresh_rate);
			}
			
			numDisplayModes = SDL_GetNumDisplayModes(displayIndex);
			for (modeIndex = 0; modeIndex < numDisplayModes; modeIndex++) {
				if (SDL_GetDisplayMode(displayIndex, modeIndex, &mode) == 0) {
					printf("\t%2d: %08x,%4d,%4d,%d\n",
						   modeIndex,
						   mode.format,
						   mode.w,
						   mode.h,
						   mode.refresh_rate);
				}
			}
		}
	}
	
	if (w != NULL) {
		int displayIndex;
		SDL_DisplayMode mode;

		displayIndex = SDL_GetWindowDisplayIndex(w);
		
		printf("Window display index: %d\n", displayIndex);
		if (SDL_GetWindowDisplayMode(w, &mode) == 0) {
			printf("Window display mode: %08x,%4d,%4d,%d\n",
				   mode.format,
				   mode.w,
				   mode.h,
				   mode.refresh_rate);
		}

		int width, height;
		SDL_GetWindowSize(w, &width, &height);
		printf("Window size: %4d,%4d\n", width, height);

		SDL_GL_GetDrawableSize(w, &width, &height);
		printf("Window drawable size: %4d,%4d\n", width, height);
	}
}
#endif

static void SetWindowSize(int PhysicalWidth, int PhysicalHeight, int VirtualWidth, int VirtualHeight)
{
#if defined(WINDOW_SIZE_DEBUG)
	printf("SetWindowSize(%d,%d,%d,%d); %d\n", PhysicalWidth, PhysicalHeight, VirtualWidth, VirtualHeight, CurrentVideoMode);
#endif

	ViewportWidth = PhysicalWidth;
	ViewportHeight = PhysicalHeight;
	DrawableWidth = ViewportWidth;
	DrawableHeight = ViewportHeight;

	ScreenDescriptorBlock.SDB_Width     = VirtualWidth;
	ScreenDescriptorBlock.SDB_Height    = VirtualHeight;
	ScreenDescriptorBlock.SDB_CentreX   = VirtualWidth/2;
	ScreenDescriptorBlock.SDB_CentreY   = VirtualHeight/2;
	ScreenDescriptorBlock.SDB_ProjX     = VirtualWidth/2;
	ScreenDescriptorBlock.SDB_ProjY     = VirtualHeight/2;
	ScreenDescriptorBlock.SDB_ClipLeft  = 0;
	ScreenDescriptorBlock.SDB_ClipRight = VirtualWidth;
	ScreenDescriptorBlock.SDB_ClipUp    = 0;
	ScreenDescriptorBlock.SDB_ClipDown  = VirtualHeight;

	if (window != NULL) {
		SDL_SetWindowSize(window, PhysicalWidth, PhysicalHeight);

		SDL_GL_GetDrawableSize(window, &DrawableWidth, &DrawableHeight);
		pglViewport(0, 0, DrawableWidth, DrawableHeight);
	}
	
#if defined(WINDOW_SIZE_DEBUG)
	DumpVideoModeInfo(window);
#endif
}

static int SetSoftVideoMode(int Width, int Height, int Depth)
{
	//TODO: clear surface

	RenderingMode = RENDERING_MODE_SOFTWARE;
	ScanDrawMode = ScanDrawD3DHardwareRGB;
	GotMouse = 1;

	// reset input
	IngameKeyboardInput_ClearBuffer();

	SetWindowSize(ViewportWidth, ViewportHeight, Width, Height);

	return 0;
}

/* ** */
static void load_opengl_library(const char *lib)
{
	char tmppath[PATH_MAX];
	size_t len, copylen;
	
	if (lib == NULL) {
		if (SDL_GL_LoadLibrary(NULL) == 0) {
			/* success */
			return;
		}
		
		fprintf( stderr, "ERROR: no opengl libraries given\n" );
		exit( EXIT_FAILURE );
	}
	
	while (lib != NULL && *lib) {
		len = strcspn(lib, ":");
		
		copylen = min(len, PATH_MAX-1);
		
		strncpy(tmppath, lib, copylen);
		tmppath[copylen] = 0;
		
		if (SDL_GL_LoadLibrary(tmppath) == 0) {
			/* success */
			return;
		}
		
		lib += len;
		lib += strspn(lib, ":");
	}
	
	fprintf(stderr, "ERROR: unable to initialize opengl library: %s\n", SDL_GetError());
	exit(EXIT_FAILURE);
}

/* ** */
static int SDLCALL SDLEventFilter(void* userData, SDL_Event* event) {
	(void) userData;

	//printf("SDLEventFilter: %d\n", event->type);
	
	switch (event->type) {
		case SDL_APP_TERMINATING:
			AvP.MainLoopRunning = 0; /* TODO */
			break;
	}
	
	return 1;
}

static int InitSDLVideo(void) {
	return 0;
}

static int SetOGLVideoMode(int Width, int Height)
{
	GLenum status;
	int firsttime = 0;
	int oldflags;
	int flags;
	
	RenderingMode = RENDERING_MODE_OPENGL;
	ScanDrawMode = ScanDrawD3DHardwareRGB;
	GotMouse = 1;

#if defined(FIXED_WINDOW_SIZE)
	// force the game to use the full desktop
	SDL_DisplayMode dm;
	if (SDL_GetDesktopDisplayMode(0, &dm) == 0) {
		Width = dm.w;
		Height = dm.h;
	}
#endif

	if (window == NULL) {
		firsttime = 1;

		load_ogl_functions(0);

		flags = SDL_WINDOW_OPENGL|SDL_WINDOW_ALLOW_HIGHDPI;

#if defined(FIXED_WINDOW_SIZE)
		flags |= SDL_WINDOW_BORDERLESS;
		flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
		if (WantFullscreen) {
			flags |= (WantResolutionChange != 0 ? SDL_WINDOW_FULLSCREEN : SDL_WINDOW_FULLSCREEN_DESKTOP);
		}

		// the game doesn't properly support window resizing
		//flags |= SDL_WINDOW_RESIZABLE;
#endif

		// reset input
		IngameKeyboardInput_ClearBuffer();
		
		// force restart the video system
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
		SDL_InitSubSystem(SDL_INIT_VIDEO);

		// set OpenGL attributes first
#if defined(USE_OPENGL_ES)
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#endif
		// These should be configurable video options.
		// If user requests 8bpp, try that, else fall back to 5.
		// Same with depth.  Try 32, 24, 16.
		SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 5);
		SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 5);
		SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 5);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

		load_opengl_library(opengl_library);

		// These should be configurable video options.
		//SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
		//SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);

		window = SDL_CreateWindow("Aliens vs Predator",
								  SDL_WINDOWPOS_UNDEFINED,
								  SDL_WINDOWPOS_UNDEFINED,
								  WindowWidth,
								  WindowHeight,
								  flags);
		if (window == NULL) {
			fprintf(stderr, "(OpenGL) SDL SDL_CreateWindow failed: %s\n", SDL_GetError());
			exit(EXIT_FAILURE);
		}
		
		context = SDL_GL_CreateContext(window);
		if (context == NULL) {
			fprintf(stderr, "(OpenGL) SDL SDL_GL_CreateContext failed: %s\n", SDL_GetError());
			exit(EXIT_FAILURE);
		}
		SDL_GL_MakeCurrent(window, context);

		// These should be configurable video options.
		SDL_GL_SetSwapInterval(1);

		load_ogl_functions(1);

		SDL_GL_GetDrawableSize(window, &Width, &Height);
#if defined(WINDOW_SIZE_DEBUG)
		printf("glViewport(0, 0, %d, %d)\n", Width, Height);
#endif
		pglViewport(0, 0, Width, Height);

		// create fullscreen window texture
		pglGenTextures(1, &FullscreenTexture);

		pglBindTexture(GL_TEXTURE_2D, FullscreenTexture);

		pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		FullscreenTextureWidth = 640;
		FullscreenTextureHeight = 480;
		pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, FullscreenTextureWidth, FullscreenTextureHeight, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);

		// this should be deleted and rebuilt when the screen size changes
		GLint maxRenderbufferSize;
		GLint maxTextureSize;
		GLint maxViewportDims;
		GLint maxRenderSize;

		pglGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &maxRenderbufferSize);
		pglGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
		pglGetIntegerv(GL_MAX_VIEWPORT_DIMS, &maxViewportDims);
		printf("DEBUG:%d,%d,%d\n", maxRenderbufferSize, maxTextureSize, maxViewportDims);

#if defined(__SWITCH__)
		{
			/* [Claude 17/12/2026] O port desenhava cada quadro em 2x2 vezes a resolucao da tela
			 * (supersampling): 2560x1440 em 720p e 3840x2160 em 1080p, o maior custo de GPU medido.
			 * Agora o jogador escolhe no menu: Performance (1,5x) ou Visual Quality (2x). O tamanho
			 * e calculado em AvpApplyGraphicsMode; aqui so a primeira alocacao. */
			FramebufferBaseWidth = Width;
			FramebufferBaseHeight = Height;
			FramebufferMaxSize = 0;
			AvpLoadGraphicsMode();
			AvpGraphicsModeApplied = -1;
			AvpApplyGraphicsMode();
		}
#else
		FramebufferTextureWidth = Width * 2;
		FramebufferTextureHeight = Height * 2;
#endif
		printf("DEBUG2:%d,%d\n", FramebufferTextureWidth, FramebufferTextureHeight);

		maxRenderSize = maxRenderbufferSize;
		if (maxRenderSize > maxTextureSize) {
			maxRenderSize = maxTextureSize;
		}
		if (maxRenderSize > maxViewportDims) {
			maxRenderSize = maxViewportDims;
		}

		if (FramebufferTextureWidth > maxRenderSize) {
			FramebufferTextureWidth = maxRenderSize;
		}
		if (FramebufferTextureHeight > maxRenderSize) {
			FramebufferTextureHeight = maxRenderSize;
		}
		printf("DEBUG3:%d,%d\n", FramebufferTextureWidth, FramebufferTextureHeight);
#if defined(__SWITCH__)
		FramebufferMaxSize = maxRenderSize; /* limite para as trocas de modo em jogo */
#endif

		pglGenTextures(1, &FramebufferTexture);
		pglGenFramebuffers(1, &FramebufferObject);
		pglGenRenderbuffers(1, &FramebufferDepthObject);

		pglBindTexture(GL_TEXTURE_2D, FramebufferTexture);
		pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, FramebufferTextureWidth, FramebufferTextureHeight, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);

		pglBindTexture(GL_TEXTURE_2D, 0);
		pglBindFramebuffer(GL_FRAMEBUFFER, FramebufferObject);
		pglFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, FramebufferTexture, 0);
		pglBindRenderbuffer(GL_RENDERBUFFER, FramebufferDepthObject);
		pglRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, FramebufferTextureWidth, FramebufferTextureHeight);
		pglFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, FramebufferDepthObject);

		pglGenBuffers(1, &FullscreenArrayBuffer);
		pglGenBuffers(1, &FullscreenElementArrayBuffer);

		check_for_errors();

		status = pglCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status != GL_FRAMEBUFFER_COMPLETE) {
			fprintf(stderr, "Incomplete framebuffer, status:%04x\n", status);
		}

		pglBindFramebuffer(GL_FRAMEBUFFER, 0);
		pglBindRenderbuffer(GL_RENDERBUFFER, 0);
	}

	SDL_GetWindowSize(window, &Width, &Height);

	SetWindowSize(Width, Height, Width, Height);
	
	int NewWidth, NewHeight;
	SDL_GetWindowSize(window, &NewWidth, &NewHeight);
	if (Width != NewWidth || Height != NewHeight) {
		//printf("Failed to change size: %d,%d vs. %d,%d\n", Width, Height, NewWidth, NewHeight);
		//Width = NewWidth;
		//Height = NewHeight;
		//SetWindowSize(Width, Height, Width, Height);
	}

	pglEnable(GL_BLEND);
	pglBlendFunc(GL_SRC_ALPHA, GL_ONE);
		
	pglEnable(GL_DEPTH_TEST);
	pglDepthFunc(GL_LEQUAL);
	pglDepthMask(GL_TRUE);
	pglDepthRange(0.0, 1.0);

	pglDisable(GL_CULL_FACE);
	
	pglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	
	InitOpenGL(firsttime);
	
	check_for_errors();

	return 0;
}

int InitialiseWindowsSystem(HANDLE hInstance, int nCmdShow, int WinInitMode)
{
	return 0;
}

int ExitWindowsSystem()
{
	if (joy != NULL) {
		SDL_JoystickClose(joy);
	}

	if (FullscreenTexture != 0) {
		pglDeleteTextures(1, &FullscreenTexture);
	}
	FullscreenTexture = 0;

	if (FullscreenArrayBuffer != 0) {
		pglDeleteBuffers(1, &FullscreenArrayBuffer);
	}
	FullscreenArrayBuffer = 0;

	if (FullscreenElementArrayBuffer != 0) {
		pglDeleteBuffers(1, &FullscreenElementArrayBuffer);
	}
	FullscreenElementArrayBuffer = 0;

	load_ogl_functions(0);
	
	if (surface != NULL) {
		SDL_FreeSurface(surface);
	}
	surface = NULL;

	if (context != NULL) {
		SDL_GL_DeleteContext(context);
	}
	context = NULL;

	if (window != NULL) {
		SDL_DestroyWindow(window);
	}
	window = NULL;

	return 0;
}

static int GotPrintScn, HavePrintScn;

static int KeySymToKey(int keysym)
{
	switch(keysym) {
		case SDLK_ESCAPE:
			return KEY_ESCAPE;
			
		case SDLK_0:
			return KEY_0;
		case SDLK_1:
			return KEY_1;
		case SDLK_2:
			return KEY_2;
		case SDLK_3:
			return KEY_3;
		case SDLK_4:
			return KEY_4;
		case SDLK_5:
			return KEY_5;
		case SDLK_6:
			return KEY_6;
		case SDLK_7:
			return KEY_7;
		case SDLK_8:
			return KEY_8;
		case SDLK_9:
			return KEY_9;
		
		case SDLK_a:
			return KEY_A;
		case SDLK_b:
			return KEY_B;
		case SDLK_c:
			return KEY_C;
		case SDLK_d:
			return KEY_D;
		case SDLK_e:
			return KEY_E;
		case SDLK_f:
			return KEY_F;
		case SDLK_g:
			return KEY_G;
		case SDLK_h:
			return KEY_H;
		case SDLK_i:
			return KEY_I;
		case SDLK_j:
			return KEY_J;
		case SDLK_k:
			return KEY_K;
		case SDLK_l:
			return KEY_L;
		case SDLK_m:
			return KEY_M;
		case SDLK_n:
			return KEY_N;
		case SDLK_o:
			return KEY_O;
		case SDLK_p:
			return KEY_P;
		case SDLK_q:
			return KEY_Q;
		case SDLK_r:
			return KEY_R;
		case SDLK_s:
			return KEY_S;
		case SDLK_t:
			return KEY_T;
		case SDLK_u:
			return KEY_U;
		case SDLK_v:
			return KEY_V;
		case SDLK_w:
			return KEY_W;
		case SDLK_x:
			return KEY_X;
		case SDLK_y:
			return KEY_Y;
		case SDLK_z:
			return KEY_Z;
				
		case SDLK_LEFT:
			return KEY_LEFT;
		case SDLK_RIGHT:
			return KEY_RIGHT;
		case SDLK_UP:
			return KEY_UP;
		case SDLK_DOWN:
			return KEY_DOWN;		
		case SDLK_RETURN:
			return KEY_CR;
		case SDLK_TAB:
			return KEY_TAB;
		case SDLK_INSERT:
			return KEY_INS;
		case SDLK_DELETE:
			return KEY_DEL;
		case SDLK_END:
			return KEY_END;
		case SDLK_HOME:
			return KEY_HOME;
		case SDLK_PAGEUP:
			return KEY_PAGEUP;
		case SDLK_PAGEDOWN:
			return KEY_PAGEDOWN;
		case SDLK_BACKSPACE:
			return KEY_BACKSPACE;
		case SDLK_COMMA:
			return KEY_COMMA;
		case SDLK_PERIOD:
			return KEY_FSTOP;
		case SDLK_SPACE:
			return KEY_SPACE;
			
		case SDLK_LSHIFT:
			return KEY_LEFTSHIFT;
		case SDLK_RSHIFT:
			return KEY_RIGHTSHIFT;
		case SDLK_LALT:
			return KEY_LEFTALT;
		case SDLK_RALT:
			return KEY_RIGHTALT;
		case SDLK_LCTRL:
			return KEY_LEFTCTRL;
		case SDLK_RCTRL:
			return KEY_RIGHTCTRL;

		case SDLK_CAPSLOCK:
			return KEY_CAPS;
		case SDLK_NUMLOCKCLEAR:
			return KEY_NUMLOCK;
		case SDLK_SCROLLLOCK:
			return KEY_SCROLLOK;
			
		case SDLK_KP_0:
			return KEY_NUMPAD0;
		case SDLK_KP_1:
			return KEY_NUMPAD1;
		case SDLK_KP_2:
			return KEY_NUMPAD2;
		case SDLK_KP_3:
			return KEY_NUMPAD3;
		case SDLK_KP_4:
			return KEY_NUMPAD4;
		case SDLK_KP_5:
			return KEY_NUMPAD5;
		case SDLK_KP_6:
			return KEY_NUMPAD6;
		case SDLK_KP_7:
			return KEY_NUMPAD7;
		case SDLK_KP_8:
			return KEY_NUMPAD8;
		case SDLK_KP_9:
			return KEY_NUMPAD9;
		case SDLK_KP_MINUS:
			return KEY_NUMPADSUB;
		case SDLK_KP_PLUS:
			return KEY_NUMPADADD;
		case SDLK_KP_PERIOD:
			return KEY_NUMPADDEL;
		case SDLK_KP_ENTER:
			return KEY_NUMPADENTER;
		case SDLK_KP_DIVIDE:
			return KEY_NUMPADDIVIDE;
		case SDLK_KP_MULTIPLY:
			return KEY_NUMPADMULTIPLY;
	
		case SDLK_LEFTBRACKET:
			return KEY_LBRACKET;
		case SDLK_RIGHTBRACKET:
			return KEY_RBRACKET;
		case SDLK_SEMICOLON:
			return KEY_SEMICOLON;
		case SDLK_QUOTE:
			return KEY_APOSTROPHE;
		case SDLK_BACKQUOTE:
			return KEY_GRAVE;
		case SDLK_BACKSLASH:
			return KEY_BACKSLASH;
		case SDLK_SLASH:
			return KEY_SLASH;
/*		case SDLK_
			return KEY_CAPITAL; */
		case SDLK_MINUS:
			return KEY_MINUS;
		case SDLK_EQUALS:
			return KEY_EQUALS;
		case SDLK_LGUI:
			return KEY_LWIN;
		case SDLK_RGUI:
			return KEY_RWIN;
/*		case SDLK_
			return KEY_APPS; */
		
		case SDLK_F1:
			return KEY_F1;
		case SDLK_F2:
			return KEY_F2;
		case SDLK_F3:
			return KEY_F3;
		case SDLK_F4:
			return KEY_F4;
		case SDLK_F5:
			return KEY_F5;
		case SDLK_F6:
			return KEY_F6;
		case SDLK_F7:
			return KEY_F7;
		case SDLK_F8:
			return KEY_F8;
		case SDLK_F9:
			return KEY_F9;
		case SDLK_F10:
			return KEY_F10;
		case SDLK_F11:
			return KEY_F11;
		case SDLK_F12:
			return KEY_F12;

/* finish foreign keys */

		default:
			return -1;
	}
}

static void handle_keypress(int key, int unicode, int press)
{	
	if (key == -1)
		return;

	if (press) {
		switch(key) {
			case KEY_CR:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_CHAR('\r');
				break;
			case KEY_BACKSPACE:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_BACK);
				break;
			case KEY_END:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_END);
				break;
			case KEY_HOME:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_HOME);
				break;
			case KEY_LEFT:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_LEFT);
				break;
			case KEY_UP:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_UP);
				break;
			case KEY_RIGHT:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_RIGHT);
				break;
			case KEY_DOWN:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_DOWN);
				break;
			case KEY_INS:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_INSERT);
				break;
			case KEY_DEL:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_DELETE);
				break;
			case KEY_TAB:
				RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_KEYDOWN(VK_TAB);
				break;
			default:
				break;
		}
	}
	
	if (press && !KeyboardInput[key]) {
		DebouncedKeyboardInput[key] = 1;
		DebouncedGotAnyKey = 1;
	}
	
	if (press)
		GotAnyKey = 1;
	KeyboardInput[key] = press;
}

void CheckForWindowsMessages()
{
	SDL_Event event;
	int x, y, buttons, wantmouse;
	
	GotAnyKey = 0;
	DebouncedGotAnyKey = 0;
	memset(DebouncedKeyboardInput, 0, sizeof(DebouncedKeyboardInput));
	
	wantmouse =	(SDL_GetRelativeMouseMode() == SDL_TRUE);

	// "keyboard" events that don't have an up event
	KeyboardInput[KEY_MOUSEWHEELUP] = 0;
	KeyboardInput[KEY_MOUSEWHEELDOWN] = 0;
	
	while (SDL_PollEvent(&event)) {
		switch(event.type) {
			case SDL_MOUSEBUTTONDOWN:
				break;
			case SDL_MOUSEBUTTONUP:
				break;
			case SDL_MOUSEWHEEL:
				if (wantmouse) {
					if (event.wheel.y < 0) {
						handle_keypress(KEY_MOUSEWHEELDOWN, 0, 1);
					} else if (event.wheel.y > 0) {
						handle_keypress(KEY_MOUSEWHEELUP, 0, 1);
					}
				}
				break;
			case SDL_TEXTINPUT: {
					int unicode = event.text.text[0]; //TODO convert to utf-32
					if (unicode && !(unicode & 0xFF80)) {
						RE_ENTRANT_QUEUE_WinProc_AddMessage_WM_CHAR(unicode);
						KeyboardEntryQueue_Add(unicode);
					}
				}
				break;
			case SDL_KEYDOWN:
				if (event.key.keysym.sym == SDLK_PRINTSCREEN) {
					if (HavePrintScn == 0)
						GotPrintScn = 1;
					HavePrintScn = 1;
				} else {
					handle_keypress(KeySymToKey(event.key.keysym.sym), 0, 1);
				}
				break;
			case SDL_KEYUP:
				if (event.key.keysym.sym == SDLK_PRINTSCREEN) {
					GotPrintScn = 0;
					HavePrintScn = 0;
				} else {
					handle_keypress(KeySymToKey(event.key.keysym.sym), 0, 0);
				}
				break;
			case SDL_WINDOWEVENT:
				switch (event.window.event) {
					case SDL_WINDOWEVENT_FOCUS_LOST:
						// disable mouse grab?
						break;
					case SDL_WINDOWEVENT_RESIZED:
#if defined(WINDOW_SIZE_DEBUG)
						printf("Window Resized %d,%d\n", event.window.data1, event.window.data2);
#endif
						WindowWidth = event.window.data1;
						WindowHeight = event.window.data2;
						if (RenderingMode == RENDERING_MODE_SOFTWARE) {
							SetWindowSize(WindowWidth, WindowHeight, 640, 480);
						} else {
							SetWindowSize(WindowWidth, WindowHeight, WindowWidth, WindowHeight);
						}
						if (pglViewport != NULL) {
							SDL_GL_GetDrawableSize(window, &WindowWidth, &WindowHeight);
							pglViewport(0, 0, WindowWidth, WindowHeight);
						}
						break;
				}
				break;
			case SDL_QUIT:
				AvP.MainLoopRunning = 0; /* TODO */
				exit(0); //TODO
				break;
		}
	}
	
	buttons = SDL_GetRelativeMouseState(&x, &y);
	
	if (wantmouse) {
		if (buttons & SDL_BUTTON(1))
			handle_keypress(KEY_LMOUSE, 0, 1);
		else
			handle_keypress(KEY_LMOUSE, 0, 0);
		if (buttons & SDL_BUTTON(2))
			handle_keypress(KEY_MMOUSE, 0, 1);
		else
			handle_keypress(KEY_MMOUSE, 0, 0);
		if (buttons & SDL_BUTTON(3))
			handle_keypress(KEY_RMOUSE, 0, 1);
		else
			handle_keypress(KEY_RMOUSE, 0, 0);

		MouseVelX = DIV_FIXED(x, NormalFrameTime);
		MouseVelY = DIV_FIXED(y, NormalFrameTime);
	} else {
		KeyboardInput[KEY_LMOUSE] = 0;
		KeyboardInput[KEY_MMOUSE] = 0;
		KeyboardInput[KEY_RMOUSE] = 0;
		MouseVelX = 0;
		MouseVelY = 0;
	}

	if (GotJoystick) {
		int numbuttons;
		
		SDL_JoystickUpdate();
		
		numbuttons = SDL_JoystickNumButtons(joy);
		if (numbuttons > 16) numbuttons = 16;

#if defined(__SWITCH__)
		/* [Claude 16/12/2026] Os botoes vem direto da libnx (avp_switch_buttons), porque a numeracao
		 * do SDL nao era a esperada: no teste, o botao de confirmar chegou como "SDL 11" e o
		 * mapeamento padrao (ZR = botao 10...) nao disparava nada. Ordem fixa da libnx:
		 * 0=A 1=B 2=X 3=Y 4=L3 5=R3 6=L 7=R 8=ZL 9=ZR 10=+ 11=- 12..15=direcional (esq, cima, dir, baixo).
		 * Nos menus, A confirma (Enter) e B volta (Esc). */
		static const char *swNames[16] = { "A", "B", "X", "Y", "L3", "R3", "L", "R", "ZL", "ZR",
		                                   "+", "-", "esquerda", "cima", "direita", "baixo" };
		unsigned swButtons = avp_switch_buttons();
		{
			static unsigned prevButtons = 0;
			static int diagButtons = 0;
			int inMenus = (main_loop_state != 5 || InGameMenusAreRunning());
			unsigned pressed = swButtons & ~prevButtons;

			for (x = 0; x < 16 && diagButtons < 60 && avp_diag_verbose(); x++) {
				if (pressed & (1u << x)) {
					avp_diag("controle: %s (KEY_JOYSTICK_BUTTON_%d) %s", swNames[x], x + 1, inMenus ? "no menu" : "no jogo");
					diagButtons++;
				}
			}
			if (inMenus) {
				if (pressed & 1u) { KeyboardInput[KEY_CR] = 1; DebouncedKeyboardInput[KEY_CR] = 1; DebouncedGotAnyKey = 1; }
				if (pressed & 2u) { KeyboardInput[KEY_ESCAPE] = 1; DebouncedKeyboardInput[KEY_ESCAPE] = 1; DebouncedGotAnyKey = 1; }
			}
			prevButtons = swButtons;
		}
		numbuttons = 16;
#define AVP_JOY_BUTTON(i) ((swButtons >> (i)) & 1u)
#else
#define AVP_JOY_BUTTON(i) SDL_JoystickGetButton(joy, (i))
#endif

		for (x = 0; x < numbuttons; x++) {
			if (AVP_JOY_BUTTON(x)) {
				GotAnyKey = 1;
				if(KEY_JOYSTICK_BUTTON_1+x == KEY_JOYSTICK_BUTTON_12)
				{
					if (!KeyboardInput[KEY_CR]) {
						KeyboardInput[KEY_CR] = 1;
						DebouncedKeyboardInput[KEY_CR] = 1;
						DebouncedGotAnyKey = 1;
					}
					continue;
				}
				else if(KEY_JOYSTICK_BUTTON_1+x == KEY_JOYSTICK_BUTTON_11)
				{
					if (!KeyboardInput[KEY_ESCAPE]) {
						KeyboardInput[KEY_ESCAPE] = 1;
						DebouncedKeyboardInput[KEY_ESCAPE] = 1;
						DebouncedGotAnyKey = 1;
					}
					continue;
				}
				
				if (!KeyboardInput[KEY_JOYSTICK_BUTTON_1+x]) {
					KeyboardInput[KEY_JOYSTICK_BUTTON_1+x] = 1;
					DebouncedKeyboardInput[KEY_JOYSTICK_BUTTON_1+x] = 1;
					DebouncedGotAnyKey = 1;
				}
			} else {
				if(KEY_JOYSTICK_BUTTON_1+x == KEY_JOYSTICK_BUTTON_12)
				{
					KeyboardInput[KEY_CR] = 0;
				}
				else if(KEY_JOYSTICK_BUTTON_1+x == KEY_JOYSTICK_BUTTON_11)
				{
					KeyboardInput[KEY_ESCAPE] = 0;
				}
				KeyboardInput[KEY_JOYSTICK_BUTTON_1+x] = 0;
			}	
		}

		if(main_loop_state != 5 || InGameMenusAreRunning()) { /* Not Ingame */
			#ifndef JOYSTICK_DEAD_ZONE
			#define JOYSTICK_DEAD_ZONE 6000
			#endif
			int axes = SDL_JoystickNumAxes(joy);
			int xPos = 0, yPos = 0;
			
			if (axes > 0) {
				xPos = SDL_JoystickGetAxis(joy, 0) + 32768;
			}

			if (axes > 1) {
				yPos = SDL_JoystickGetAxis(joy, 1) + 32768;
			}
			
			int yAxis = (32768-yPos)*2;
			if(yAxis>JOYSTICK_DEAD_ZONE)
			{
				KeyboardInput[KEY_UP] = 1;
				DebouncedKeyboardInput[KEY_UP] = 1;
			}	
			else if(yAxis<-JOYSTICK_DEAD_ZONE)
			{
				KeyboardInput[KEY_DOWN] = 1;
				DebouncedKeyboardInput[KEY_DOWN] = 1;
			}
			else
			{
				KeyboardInput[KEY_UP] = 0;
				KeyboardInput[KEY_DOWN] = 0;
			}

			int xAxis = (xPos-32768)*2;
			if(xAxis>JOYSTICK_DEAD_ZONE)
			{
				KeyboardInput[KEY_RIGHT] = 1;
				DebouncedKeyboardInput[KEY_RIGHT] = 1;
			}	
			else if(xAxis<-JOYSTICK_DEAD_ZONE)
			{
				KeyboardInput[KEY_LEFT] = 1;
				DebouncedKeyboardInput[KEY_LEFT] = 1;
			}
			else
			{
				KeyboardInput[KEY_LEFT] = 0;
				KeyboardInput[KEY_RIGHT] = 0;
			}
		}
	}

//#warning Redo WantX, need to split it out better so fullscreen can temporary set relative without clobbering user setting
	if ((KeyboardInput[KEY_LEFTALT]||KeyboardInput[KEY_RIGHTALT]) && DebouncedKeyboardInput[KEY_CR]) {
		if (WantFullscreenToggle != 0) {
			int displayMode = SDL_GetWindowFlags(window);
			//printf("Current window mode:%08x\n", displayMode);
			if ((displayMode & (SDL_WINDOW_FULLSCREEN|SDL_WINDOW_FULLSCREEN_DESKTOP)) != 0) {
				SDL_SetWindowFullscreen(window, 0);
			} else {
				SDL_SetWindowFullscreen(window, WantResolutionChange ? SDL_WINDOW_FULLSCREEN : SDL_WINDOW_FULLSCREEN_DESKTOP);
			}

			displayMode = SDL_GetWindowFlags(window);
			//printf("New window mode:%08x\n", displayMode);
			if ((displayMode & (SDL_WINDOW_FULLSCREEN|SDL_WINDOW_FULLSCREEN_DESKTOP)) != 0) {
				SDL_SetRelativeMouseMode(SDL_TRUE);
				WantFullscreen = 1;
			} else {
				SDL_SetRelativeMouseMode(WantMouseGrab ? SDL_TRUE : SDL_FALSE);
				WantFullscreen = 0;
			}
		}
	}

	if (KeyboardInput[KEY_LEFTCTRL] && DebouncedKeyboardInput[KEY_G]) {
		int IsWindowed = (SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN|SDL_WINDOW_FULLSCREEN_DESKTOP)) == 0;

		if (IsWindowed) {
			WantMouseGrab = WantMouseGrab != 0 ? 0 : 1;
			if (WantMouseGrab != 0) {
				SDL_SetRelativeMouseMode(SDL_TRUE);
			} else {
				SDL_SetRelativeMouseMode(SDL_FALSE);
			}
			WantMouseGrab = (SDL_GetRelativeMouseMode() == SDL_TRUE);
		}
	}

	// a second reset of relative mouse state because
	// enabling relative mouse mode moves the mouse
	SDL_GetRelativeMouseState(NULL, NULL);

	if (GotPrintScn) {
		GotPrintScn = 0;
		
		ScreenShot();
	}
}
        
void InGameFlipBuffers()
{
#if !defined(NDEBUG)
	check_for_errors();
#endif

	pglBindFramebuffer(GL_FRAMEBUFFER, 0);
	pglBindRenderbuffer(GL_RENDERBUFFER, 0);
	pglViewport(0, 0, DrawableWidth, DrawableHeight);
	pglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

#if defined(__SWITCH__)
	/* [Claude 17/12/2026] reducao com filtro Voodoo (ver AVP_FRAGMENT_SHADER_SOURCE_RESOLVE) */
	if (AvpGraphicsModeApplied == 1) /* Voodoo 3 3000 Mode: saida 16 bits com filtro */
		DrawFullscreenTexture_Voodoo(FramebufferTexture, FramebufferTextureWidth, FramebufferTextureHeight);
	else
		DrawFullscreenTexture_Resolve(FramebufferTexture, FramebufferTextureWidth, FramebufferTextureHeight);
#else
	DrawFullscreenTexture(FramebufferTexture);
#endif

#if !defined(NDEBUG)
	check_for_errors();
#endif

	SDL_GL_SwapWindow(window);

#if defined(__SWITCH__)
	AvpApplyGraphicsMode(); /* troca de modo grafico escolhida no menu de pausa */
#endif

	pglBindFramebuffer(GL_FRAMEBUFFER, FramebufferObject);
	pglBindRenderbuffer(GL_RENDERBUFFER, FramebufferDepthObject);
	pglViewport(0, 0, FramebufferTextureWidth, FramebufferTextureHeight);
	pglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void FlipBuffers()
{
#if defined(__SWITCH__)
	AvpApplyGraphicsMode(); /* troca escolhida no menu principal (o desenho interno nao esta em uso) */
#endif
	pglBindFramebuffer(GL_FRAMEBUFFER, 0);
	pglBindRenderbuffer(GL_RENDERBUFFER, 0);

	pglViewport(0, 0, DrawableWidth, DrawableHeight);
	pglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	pglDisable(GL_BLEND);
	pglDisable(GL_DEPTH_TEST);

	pglBindTexture(GL_TEXTURE_2D, FullscreenTexture);
	pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	pglTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 640, 480, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, surface->pixels);

	GLfloat x0;
	GLfloat x1;
	GLfloat y0;
	GLfloat y1;
	GLfloat s0;
	GLfloat s1;
	GLfloat t0;
	GLfloat t1;

	// figure out the best way to fit the 640x480 virtual window
	GLfloat a = DrawableHeight * 640.0f / 480.0f;
	GLfloat b = DrawableWidth * 480.0f / 640.0f;

	if (a <= DrawableWidth) {
		// a x DrawableHeight window
		y0 = -1.0f;
		y1 =  1.0f;

		x1 = 1.0 - (DrawableWidth - a) / DrawableWidth;
		x0 = -x1;
	} else {
		// DrawableWidth x b window
		x0 = -1.0f;
		x1 =  1.0f;

		y1 = 1.0 - (DrawableHeight - b) / DrawableHeight;
		y0 = -y1;
	}

	s0 = 0.0f;
	s1 = 640.0f / (float) FullscreenTextureWidth;
	t0 = 0.0f;
	t1 = 480.0f / (float) FullscreenTextureHeight;

	GLfloat v[4*4];
	GLshort s[6];

	v[0+0*4] = x0;
	v[1+0*4] = y0;
	v[2+0*4] = s0;
	v[3+0*4] = t1;
	v[0+1*4] = x1;
	v[1+1*4] = y0;
	v[2+1*4] = s1;
	v[3+1*4] = t1;
	v[0+2*4] = x1;
	v[1+2*4] = y1;
	v[2+2*4] = s1;
	v[3+2*4] = t0;
	v[0+3*4] = x0;
	v[1+3*4] = y1;
	v[2+3*4] = s0;
	v[3+3*4] = t0;

	s[0] = 0;
	s[1] = 1;
	s[2] = 2;
	s[3] = 0;
	s[4] = 2;
	s[5] = 3;

	SelectProgram(AVP_SHADER_PROGRAM_NO_COLOR_NO_DISCARD);

	// slow webgl compatibility changes
	pglBindBuffer(GL_ARRAY_BUFFER, FullscreenArrayBuffer);
	pglBindBuffer(GL_ELEMENT_ARRAY_BUFFER, FullscreenElementArrayBuffer);
	pglBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STREAM_DRAW);
	pglBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(s), s, GL_STREAM_DRAW);

	pglVertexAttribPointer(OPENGL_VERTEX_ATTRIB_INDEX, 2, GL_FLOAT, GL_FALSE, 4*sizeof(GLfloat), (const GLvoid*) 0);
	pglVertexAttribPointer(OPENGL_TEXCOORD_ATTRIB_INDEX, 2, GL_FLOAT, GL_FALSE, 4*sizeof(GLfloat), (const GLvoid*) 8);

	pglDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (const GLvoid*) 0);

	pglBindTexture(GL_TEXTURE_2D, 0);

#if !defined(NDEBUG)
	check_for_errors();
#endif

	SDL_GL_SwapWindow(window);
}

char *AvpCDPath = 0;

#if !defined(_MSC_VER)
static const struct option getopt_long_options[] = {
{ "help",	0,	NULL,	'h' },
{ "version",	0,	NULL,	'v' },
{ "fullscreen",	0,	NULL,	'f' },
{ "windowed",	0,	NULL,	'w' },
{ "nosound",	0,	NULL,	's' },
{ "nocdrom",	0,	NULL,	'c' },
{ "nojoy",	0,	NULL,	'j' },
{ "debug",	0,	NULL,	'd' },
{ "withgl",	1,	NULL,	'g' },
/*
{ "loadrifs",	1,	NULL,	'l' },
{ "server",	0,	someval,	1 },
{ "client",	1,	someval,	2 },
*/
{ NULL,		0,	NULL,	0 },
};
#endif

static const char *usage_string =
"Aliens vs Predator Linux - http://www.icculus.org/avp/\n"
"Based on Rebellion Developments AvP Gold source\n"
"      [-h | --help]           Display this help message\n"
"      [-v | --version]        Display the game version\n"
"      [-f | --fullscreen]     Run the game fullscreen\n"
"      [-w | --windowed]       Run the game in a window\n"
"      [-s | --nosound]        Do not access the soundcard\n"
"      [-c | --nocdrom]        Do not access the CD-ROM\n"
"      [-j | --nojoy]          Do not access the joystick\n"
"      [-g | --withgl] [x]     Use [x] instead of /usr/lib/libGL.so.1 for OpenGL\n"
;

static int menusActive = 0;
static int thisLevelHasBeenCompleted = 0;

extern void setup_nxlink(void);
int main(int argc, char *argv[])
{			
	setup_nxlink();
	
#if !defined(_MSC_VER)
	int c;
	
	opterr = 0;
	while ((c = getopt_long(argc, argv, "hvfwscdg:", getopt_long_options, NULL)) != -1) {
		switch(c) {
			case 'h':
				printf("%s", usage_string);
				exit(EXIT_SUCCESS);
			case 'v':
				printf("%s", AvPVersionString);
				exit(EXIT_SUCCESS);
			case 'f':
				WantFullscreen = 1;
				break;
			case 'w':
				WantFullscreen = 0;
				break;
			case 's':
				WantSound = 0;
				break;
			case 'c':
				WantCDRom = 0;
				break;
			case 'j':
				WantJoystick = 0;
				break;			
			case 'd': {
				extern int DebuggingCommandsActive;
				DebuggingCommandsActive = 1;
				}
				break;
			case 'g':
				opengl_library = optarg;
				break;
			default:
				printf("%s", usage_string);
				exit(EXIT_FAILURE);	
		}
	}
#endif

	InitGameDirectories(argv[0]);
	
	if (InitSDL() == -1) {
		fprintf(stderr, "Could not find a sutable resolution!\n");
		fprintf(stderr, "At least 512x384 is needed.  Does OpenGL work?\n");
		exit(EXIT_FAILURE);
	}
		
	LoadCDTrackList();
	
	SetFastRandom();

#if MARINE_DEMO
	ffInit("fastfile/mffinfo.txt","fastfile/");
#elif ALIEN_DEMO
	ffInit("alienfastfile/ffinfo.txt","alienfastfile/");
#else
	ffInit("fastfile/ffinfo.txt","fastfile/");
#endif
	InitGame();

	WindowWidth = VideoModeList[CurrentVideoMode].w;
	WindowHeight = VideoModeList[CurrentVideoMode].h;
	avp_diag("inicio: antes do contexto grafico (%dx%d)", WindowWidth, WindowHeight);
	SetOGLVideoMode(0, 0);
	avp_diag("inicio: depois de SetOGLVideoMode (janela + contexto GL)");
	SetSoftVideoMode(640, 480, 16);

	InitialVideoMode();
	avp_diag("inicio: depois de InitialVideoMode");

	/* Env_List can probably be removed */
	Env_List[0]->main = LevelName;

	avp_diag("inicio: InitialiseSystem");
	InitialiseSystem();
	avp_diag("inicio: InitialiseRenderer");
	InitialiseRenderer();

	LoadKeyConfiguration();

	avp_diag("inicio: SoundSys_Start (WantSound=%d)", WantSound);
	SoundSys_Start();
	//BinkSys_Init();

	if (WantCDRom) CDDA_Start();

	avp_diag("inicio: InitTextStrings");
	InitTextStrings();

	BuildMultiplayerLevelNameArray();

	ChangeDirectDrawObject();
	AvP.LevelCompleted = 0;
	avp_diag("inicio: LoadSounds(PLAYER)");
	LoadSounds("PLAYER");
	avp_diag("inicio: concluido, abrindo menus");

	/* is this still neccessary? */
	AvP.CurrentEnv = AvP.StartingEnv = 0;

#if ALIEN_DEMO
	AvP.PlayerType = I_Alien;
	SetLevelToLoad(AVP_ENVIRONMENT_INVASION_A);
#elif PREDATOR_DEMO
	AvP.PlayerType = I_Predator;
	SetLevelToLoad(AVP_ENVIRONMENT_INVASION_P);
#elif MARINE_DEMO
	AvP.PlayerType = I_Marine;
	SetLevelToLoad(AVP_ENVIRONMENT_INVASION);
#endif

	main_loop_state = 1;
	
	while(1)
		main_loop();
		
	return 0;
}

int AvP_MainMenus_Init(void);
int AvP_MainMenus_Update(void);
int AvP_MainMenus_Deinit(void);

static int MainGame_Init(void);
static int MainGame_Update(void);
static int MainGame_Deinit(void);

static void main_loop(void) {
	switch (main_loop_state) {
		case 0:
			return;

		case -1:
#if defined(__SWITCH__)
			/* [Claude 16/12/2026] "Sair" no menu principal: antes o laco parava num estado vazio
			 * (a tela congelava sem travar). No Switch volta ao Homebrew Menu; o atexit fecha o SDL. */
			avp_diag("menu: Sair escolhido, voltando ao Homebrew Menu");
			exit(EXIT_SUCCESS);
#endif
			printf("You can't exit the game!\n");
			main_loop_state = 0;
			return;

		case -999:
			printf("Unimplemented!\n");
			main_loop_state = 0;
			return;	

		case 1:
			AvP_MainMenus_Init();
			main_loop_state = 2;
			// fallthrough
		case 2: {
			int cont = AvP_MainMenus_Update();
			if (cont != 0) {
				return;
			}
		}
			// fallthrough

		case 3: {
			int cont = AvP_MainMenus_Deinit();
			if (cont != 0) {
				main_loop_state = 4;
				return;
			}
		}
			main_loop_state = -1;
			return;
		
		case 4: {
			MainGame_Init();
			main_loop_state = 5;
			// fallthrough
		}
		
		case 5: {
			int cont = MainGame_Update();
			if (cont != 0) {
				return;
			}
			// fallthrough
		}
		
		case 6: {
			MainGame_Deinit();
			main_loop_state = 1;
		}
		
	}
}

static int MainGame_Init(void) {
	menusActive = 0;
	thisLevelHasBeenCompleted = 0;
	
	/* turn off any special effects */
	d3d_light_ctrl.ctrl = LCCM_NORMAL;

	avp_diag("fase: MainGame_Init (jogador=%d, ambiente=%d)", (int)AvP.PlayerType, (int)AvP.CurrentEnv);
	SetOGLVideoMode(0, 0);

	InitialiseGammaSettings(RequestedGammaSetting);

	avp_switch_cpu_boost(1); /* [Claude 17/12/2026] CPU maxima so durante a carga */
	avp_diag("fase: load_precompiled_shapes");
	start_of_loaded_shapes = load_precompiled_shapes();

	avp_diag("fase: InitCharacter");
	InitCharacter();

	avp_diag("fase: LoadRifFile");
	LoadRifFile(); /* sets up a map */

	avp_diag("fase: AssignAllSBNames");
	AssignAllSBNames();

	avp_diag("fase: StartGame");
	StartGame();

	avp_diag("fase: ffcloseall");
	ffcloseall();

	AvP.MainLoopRunning = 1;

	avp_diag("fase: ScanImagesForFMVs");
	ScanImagesForFMVs();

	ResetFrameCounter();

	avp_switch_cpu_boost(0); /* volta o clock normal antes do jogo: o impulso derruba a GPU */
	avp_diag("fase: Game_Has_Loaded");
	Game_Has_Loaded();
	avp_diag("fase: carregamento concluido, entrando no laco do jogo");
	avp_diag_set_quiet(1); /* [Claude 17/12/2026] log leve durante a jogatina */

	ResetFrameCounter();
	
	if(AvP.Network!=I_No_Network)
	{
		/*Need to choose a starting position for the player , but first we must look
		through the network messages to find out which generator spots are currently clear*/
		netGameData.myGameState = NGS_Playing;
		MinimalNetCollectMessages();
		TeleportNetPlayerToAStartingPosition(Player->ObStrategyBlock,1);
	}

	IngameKeyboardInput_ClearBuffer();

	return 0;
}

static int MainGame_Update(void) {
	/* [Claude 16/12/2026] diagnostico: detalha os 3 primeiros quadros e depois um sinal de vida a cada 300 */
	static unsigned diagFrame = 0;
	int diagDetail = (diagFrame < 3);
	if (diagDetail)
		avp_diag("jogo: quadro %u", diagFrame);
	diagFrame++;

	/* [Claude 17/12/2026] Medicao por quadro (base das otimizacoes): simulacao (UpdateGame),
	 * desenho (AvpShowViews + HUD), troca de tela (Flip, inclui a espera pela GPU e pelo vsync) e o
	 * periodo total. A cada 300 quadros grava media e pior quadro de cada etapa, em ms. */
	static Uint64 profFreq = 0, profLastStart = 0;
	static double profSum[4], profMax[4];
	static unsigned profN = 0;
	Uint64 profT0 = SDL_GetPerformanceCounter(), profT1 = profT0, profT2 = profT0;
	if (profFreq == 0) profFreq = SDL_GetPerformanceFrequency();
	if (profLastStart) {
		double period = (double)(profT0 - profLastStart) * 1000.0 / profFreq;
		profSum[3] += period;
		if (period > profMax[3]) profMax[3] = period;
	}
	profLastStart = profT0;

	if(AvP.MainLoopRunning) {
		CheckForWindowsMessages();

		switch(AvP.GameMode) {
		case I_GM_Playing:
			if ((!menusActive || (AvP.Network!=I_No_Network && !netGameData.skirmishMode)) && !AvP.LevelCompleted) {
				/* TODO: print some debugging stuff */

				DoAllShapeAnimations();

				if (diagDetail) avp_diag("jogo: UpdateGame");
				UpdateGame();
				profT1 = SDL_GetPerformanceCounter();

				if (diagDetail) avp_diag("jogo: AvpShowViews");
				AvpShowViews();

				if (diagDetail) avp_diag("jogo: MaintainHUD");
				MaintainHUD();
				profT2 = SDL_GetPerformanceCounter();

				CheckCDAndChooseTrackIfNeeded();
#if defined(__SWITCH__)
				{
					/* [Claude 16/12/2026] alimenta a musica da fase (faixas Bink, ver cdplayer.c) */
					extern void CDDA_Management(void);
					CDDA_Management();
				}
#endif
				
				if(InGameMenusAreRunning() && ( (AvP.Network!=I_No_Network && netGameData.skirmishMode) || (AvP.Network==I_No_Network)) ) {
					SoundSys_StopAll();
				}
			} else {
				ReadUserInput();
				
				SoundSys_Management();
				
				FlushD3DZBuffer();
				
				ThisFramesRenderingHasBegun();
			}

			menusActive = AvP_InGameMenus();
			if (AvP.RestartLevel) menusActive=0;
			
			if (AvP.LevelCompleted) {
				if (!thisLevelHasBeenCompleted)
					avp_diag("saida: fase concluida, tela de estatisticas");
				SoundSys_FadeOutFast();
				DoCompletedLevelStatisticsScreen();
				thisLevelHasBeenCompleted = 1;
			}

			ThisFramesRenderingHasFinished();

			if (diagDetail) avp_diag("jogo: InGameFlipBuffers");
			if (profT2 == profT0) profT1 = profT2 = SDL_GetPerformanceCounter(); /* quadro de menu */
			InGameFlipBuffers();
			{
				Uint64 profT3 = SDL_GetPerformanceCounter();
				double v[3] = { (double)(profT1 - profT0), (double)(profT2 - profT1), (double)(profT3 - profT2) };
				int k;
				for (k = 0; k < 3; k++) {
					v[k] = v[k] * 1000.0 / profFreq;
					profSum[k] += v[k];
					if (v[k] > profMax[k]) profMax[k] = v[k];
				}
				if (++profN == 300) {
					extern int NumActiveStBlocks;
					avp_diag("perf: %.1f fps | simulacao %.1f (pior %.1f) | desenho %.1f (pior %.1f) | flip %.1f (pior %.1f) | quadro pior %.1f ms | objetos %d",
					         1000.0 * profN / (profSum[3] > 0 ? profSum[3] : 1), profSum[0] / profN, profMax[0],
					         profSum[1] / profN, profMax[1], profSum[2] / profN, profMax[2], profMax[3], NumActiveStBlocks);
					memset(profSum, 0, sizeof(profSum));
					memset(profMax, 0, sizeof(profMax));
					profN = 0;
				}
			}

			FrameCounterHandler();
			{
				PLAYER_STATUS *playerStatusPtr = (PLAYER_STATUS *) (Player->ObStrategyBlock->SBdataptr);
				
				if (!menusActive && playerStatusPtr->IsAlive && !AvP.LevelCompleted) {
					DealWithElapsedTime();
				}
			}
			break;
			
		case I_GM_Menus:
			AvP.GameMode = I_GM_Playing;
			break;
		default:
			fprintf(stderr, "AvP.MainLoopRunning: gamemode = %d\n", AvP.GameMode);
			exit(EXIT_FAILURE);
		}
		
		if (AvP.RestartLevel) {
			AvP.RestartLevel = 0;
			AvP.LevelCompleted = 0;

			FixCheatModesInUserProfile(UserProfilePtr);

			RestartLevel();
		}
	}

	return AvP.MainLoopRunning;
}

static int MainGame_Deinit(void) {
	
	/* [Claude 16/12/2026] Fim de fase: cada avp_diag percorre o heap (mallinfo), entao a ultima
	 * linha gravada antes de um crash aponta a etapa que corrompeu a memoria. */
	AvP.LevelCompleted = thisLevelHasBeenCompleted;
	avp_diag_set_quiet(0); /* log detalhado (e a prova de crash) na saida da fase */
	avp_diag("saida: MainGame_Deinit (fase concluida=%d)", thisLevelHasBeenCompleted);

	/* [Claude 17/12/2026] CAUSA DO CRASH NO FIM DA FASE (o mesmo do PC desde 1999, ver
	 * winmain.c): cada som tocando guarda um ponteiro (externalRef) para uma variavel do objeto
	 * que o tocou, e Sound_Stop grava -1 nela. O codigo original so parava os sons DEPOIS de
	 * liberar jogador, objetos e NPCs, entao gravava 0xFFFFFFFF em memoria ja liberada e
	 * corrompia o heap (crash reports: registrador com 0x0000002c_ffffffff). Agora os sons param
	 * antes de qualquer objeto ser liberado. */
	avp_diag("saida: SoundSys_StopAll (antes de liberar os objetos)");
	SoundSys_StopAll();

	FixCheatModesInUserProfile(UserProfilePtr);

	avp_diag("saida: ReleaseAllFMVTextures");
	ReleaseAllFMVTextures();

	avp_diag("saida: CONSBIND_WriteKeyBindingsToConfigFile");
	CONSBIND_WriteKeyBindingsToConfigFile();

	avp_diag("saida: DeInitialisePlayer");
	DeInitialisePlayer();

	avp_diag("saida: DeallocatePlayersMirrorImage");
	DeallocatePlayersMirrorImage();

	avp_diag("saida: KillHUD");
	KillHUD();

	avp_diag("saida: Destroy_CurrentEnvironment");
	Destroy_CurrentEnvironment();

	avp_diag("saida: DeallocateAllImages");
	DeallocateAllImages();

	avp_diag("saida: EndNPCs");
	EndNPCs();

	avp_diag("saida: ExitGame");
	ExitGame();

	//BinkSys_Release();

	avp_diag("saida: SoundSys_StopAll");
	SoundSys_StopAll();

	SoundSys_ResetFadeLevel();

	avp_diag("saida: CDDA_Stop");
	CDDA_Stop();

	if (AvP.Network != I_No_Network) {
		EndAVPNetGame();
	}

	avp_diag("saida: ClearMemoryPool");
	ClearMemoryPool();

/* go back to menu mode */
#if !(ALIEN_DEMO|PREDATOR_DEMO|MARINE_DEMO)
	avp_diag("saida: SetSoftVideoMode");
	SetSoftVideoMode(640, 480, 16);
#endif
	avp_diag("saida: concluida, voltando aos menus");

	return 0;
}
