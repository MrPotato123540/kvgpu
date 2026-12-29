// Modified: kvgpu, 2026-12-29 (applied by upstream's own build script). See docs/UPSTREAM.md.
/*
 * Copyright 2007-2010 (C) - Frictional Games
 *
 * This file is part of OALWrapper
 *
 * For conditions of distribution and use, see copyright notice in LICENSE
 */
#include "OALWrapper/OAL_EFXManager.h"
#include "OALWrapper/OAL_EffectSlot.h"
#include "OALWrapper/OAL_Effect.h"
#include "OALWrapper/OAL_Effect_Reverb.h"
#include "OALWrapper/OAL_Filter.h"
#include "OALWrapper/OAL_Device.h"

#include <SDL_thread.h>
#include <SDL_timer.h>
#include <SDL_version.h>

int SlotUpdaterThread(void* alUnusedArg);

extern cOAL_Device* gpDevice;

// Set EFX func pointers to null (maybe this should be in OAL_Device.cpp? )

// Effect Slots

LPALGENAUXILIARYEFFECTSLOTS gpOALGenAuxiliaryEffectSlots = NULL;
LPALDELETEAUXILIARYEFFECTSLOTS gpOALDeleteAuxiliaryEffectSlots = NULL;
LPALISAUXILIARYEFFECTSLOT gpOALIsAuxiliaryEffectSlot = NULL;
LPALAUXILIARYEFFECTSLOTI gpOALAuxiliaryEffectSloti = NULL;
LPALAUXILIARYEFFECTSLOTIV gpOALAuxiliaryEffectSlotiv = NULL;
LPALAUXILIARYEFFECTSLOTF gpOALAuxiliaryEffectSlotf = NULL;
LPALAUXILIARYEFFECTSLOTFV gpOALAuxiliaryEffectSlotfv = NULL;
LPALGETAUXILIARYEFFECTSLOTI gpOALGetAuxiliaryEffectSloti = NULL;
LPALGETAUXILIARYEFFECTSLOTIV gpOALGetAuxiliaryEffectSlotiv = NULL;
LPALGETAUXILIARYEFFECTSLOTF gpOALGetAuxiliaryEffectSlotf = NULL;
LPALGETAUXILIARYEFFECTSLOTFV gpOALGetAuxiliaryEffectSlotfv = NULL;

// Effects

LPALGENEFFECTS gpOALGenEffects = NULL;
LPALDELETEEFFECTS gpOALDeleteEffects = NULL;
LPALISEFFECT gpOALIsEffect = NULL;
LPALEFFECTI gpOALEffecti = NULL;
LPALEFFECTIV gpOALEffectiv = NULL;
LPALEFFECTF gpOALEffectf = NULL;
LPALEFFECTFV gpOALEffectfv = NULL;
LPALGETEFFECTI gpOALGetEffecti = NULL;
LPALGETEFFECTIV gpOALGetEffectiv = NULL;
LPALGETEFFECTF gpOALGetEffectf = NULL;
LPALGETEFFECTFV gpOALGetEffectfv = NULL;

// Filters

LPALGENFILTERS gpOALGenFilters = NULL;
LPALDELETEFILTERS gpOALDeleteFilters = NULL;
LPALISFILTER gpOALIsFilter = NULL;
LPALFILTERI gpOALFilteri = NULL;
LPALFILTERIV gpOALFilteriv = NULL;
LPALFILTERF gpOALFilterf = NULL;
LPALFILTERFV gpOALFilterfv = NULL;
LPALGETFILTERI gpOALGetFilteri = NULL;
LPALGETFILTERIV gpOALGetFilteriv = NULL;
LPALGETFILTERF gpOALGetFilterf = NULL;
LPALGETFILTERFV gpOALGetFilterfv = NULL;

cOAL_EFXManager::cOAL_EFXManager() : mlNumSlots(0), mpvSlots(NULL), mplstEffectList(NULL), mplstFilterList(NULL)  
{
}

cOAL_EFXManager::~cOAL_EFXManager()
{
}

bool cOAL_EFXManager::Initialize(int alNumSlotsHint, int alNumSends, bool abUseThreading, int alSlotUpdateFreq)
{
	DEF_FUNC_NAME(cOAL_EFXManager::Initialize);
	FUNC_USES_AL;
	
	ALuint lTempSlot[256];
    
	// Set up every EFX function pointer 

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Initializing EFX Manager...\n" );
	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Initializing function pointers...\n" );



	// Slot funcs
	gpOALGenAuxiliaryEffectSlots		=	(LPALGENAUXILIARYEFFECTSLOTS) alGetProcAddress ("alGenAuxiliaryEffectSlots");
	gpOALDeleteAuxiliaryEffectSlots	=	(LPALDELETEAUXILIARYEFFECTSLOTS) alGetProcAddress ("alDeleteAuxiliaryEffectSlots");
	gpOALIsAuxiliaryEffectSlot			=	(LPALISAUXILIARYEFFECTSLOT) alGetProcAddress ("alIsAuxiliaryEffectSlot");
	gpOALAuxiliaryEffectSloti			=	(LPALAUXILIARYEFFECTSLOTI) alGetProcAddress ("alAuxiliaryEffectSloti");
	gpOALAuxiliaryEffectSlotiv			=	(LPALAUXILIARYEFFECTSLOTIV) alGetProcAddress ("alAuxiliaryEffectSlotiv");
	gpOALAuxiliaryEffectSlotf			=	(LPALAUXILIARYEFFECTSLOTF) alGetProcAddress ("alAuxiliaryEffectSlotf");
	gpOALAuxiliaryEffectSlotfv			=	(LPALAUXILIARYEFFECTSLOTFV) alGetProcAddress ("alAuxiliaryEffectSlotfv");
	gpOALGetAuxiliaryEffectSloti		=	(LPALGETAUXILIARYEFFECTSLOTI) alGetProcAddress ("alGetAuxiliaryEffectSloti");
	gpOALGetAuxiliaryEffectSlotiv		=	(LPALGETAUXILIARYEFFECTSLOTIV) alGetProcAddress ("alGetAuxiliaryEffectSlotiv");
	gpOALGetAuxiliaryEffectSlotf		=	(LPALGETAUXILIARYEFFECTSLOTF) alGetProcAddress ("alGetAuxiliaryEffectSlotf");
	gpOALGetAuxiliaryEffectSlotfv		=	(LPALGETAUXILIARYEFFECTSLOTFV) alGetProcAddress ("alGetAuxiliaryEffectSlotfv");

	// Effect funcs
	gpOALGenEffects	=	(LPALGENEFFECTS) alGetProcAddress ("alGenEffects");
	gpOALDeleteEffects =	(LPALDELETEEFFECTS) alGetProcAddress ("alDeleteEffects");
	gpOALIsEffect		=	(LPALISEFFECT) alGetProcAddress ("alIsEffect");
	gpOALEffecti		=	(LPALEFFECTI) alGetProcAddress ("alEffecti");
	gpOALEffectiv		=	(LPALEFFECTIV) alGetProcAddress ("alEffectiv");
	gpOALEffectf		=	(LPALEFFECTF) alGetProcAddress ("alEffectf");
	gpOALEffectfv		=	(LPALEFFECTFV) alGetProcAddress ("alEffectfv");
	gpOALGetEffecti	=	(LPALGETEFFECTI) alGetProcAddress ("alGetEffecti");
	gpOALGetEffectiv	=	(LPALGETEFFECTIV) alGetProcAddress ("alGetEffectiv");
	gpOALGetEffectf	=	(LPALGETEFFECTF) alGetProcAddress ("alGetEffectf");
	gpOALGetEffectfv	=	(LPALGETEFFECTFV) alGetProcAddress ("alGetEffectfv");
	
	// Filter funcs
	gpOALGenFilters	= (LPALGENFILTERS) alGetProcAddress ("alGenFilters");
	gpOALDeleteFilters = (LPALDELETEFILTERS) alGetProcAddress ("alDeleteFilters");
	gpOALIsFilter		= (LPALISFILTER) alGetProcAddress ("alIsFilter");
	gpOALFilteri		= (LPALFILTERI) alGetProcAddress ("alFilteri");
	gpOALFilteriv		= (LPALFILTERIV) alGetProcAddress ("alFilteriv");
	gpOALFilterf		= (LPALFILTERF) alGetProcAddress ("alFilterf");
	gpOALFilterfv		= (LPALFILTERFV) alGetProcAddress ("alFilterfv");
	gpOALGetFilteri	= (LPALGETFILTERI) alGetProcAddress ("alGetFilteri");
	gpOALGetFilteriv	= (LPALGETFILTERIV) alGetProcAddress ("alGetFilteriv");
	gpOALGetFilterf	= (LPALGETFILTERF) alGetProcAddress ("alGetFilterf");
	gpOALGetFilterfv	= (LPALGETFILTERFV) alGetProcAddress ("alGetFilterfv");

	if (!(gpOALGenAuxiliaryEffectSlots && gpOALDeleteAuxiliaryEffectSlots && gpOALIsAuxiliaryEffectSlot &&
		gpOALAuxiliaryEffectSloti && gpOALAuxiliaryEffectSlotiv && gpOALAuxiliaryEffectSlotf && gpOALAuxiliaryEffectSlotfv &&
		gpOALGetAuxiliaryEffectSloti && gpOALGetAuxiliaryEffectSlotiv && gpOALGetAuxiliaryEffectSlotf && gpOALGetAuxiliaryEffectSlotfv &&

		gpOALGenEffects && gpOALDeleteEffects && gpOALIsEffect &&
		gpOALEffecti && gpOALEffectiv && gpOALEffectf && gpOALEffectfv && 
		gpOALGetEffecti && gpOALGetEffectiv && gpOALGetEffectf && gpOALGetEffectfv &&

		gpOALGenFilters && gpOALDeleteFilters && gpOALIsFilter &&
		gpOALFilteri && gpOALFilteriv && gpOALFilterf && gpOALFilterfv &&
		gpOALGetFilteri && gpOALGetFilteriv && gpOALGetFilterf && gpOALGetFilterfv))
	{
		LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Error, "Failed initializing function pointers\n" );
		return false;
	}
	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Done\n" );

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Calculating max slots...\n" );

	while ( mlNumSlots < alNumSlotsHint )
	{
		RUN_AL_FUNC(gpOALGenAuxiliaryEffectSlots(1,&lTempSlot[mlNumSlots]));
		if (!AL_ERROR_OCCURED)
		{
			LogMsg("",eOAL_LogVerbose_High, eOAL_LogMsg_Info, "Effect Slot Object successfully created\n" );
			++mlNumSlots;
		}
		else
			break;
	}

	if ( mlNumSlots == 0 )
	{
		LogMsg("",eOAL_LogVerbose_Low, eOAL_LogMsg_Error, "Error creating Slots. Failed to initialize EFX.\n" );
		return false;
	}

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Created %d Low Level Effect Slots, %d hinted\n", mlNumSlots, alNumSlotsHint);

	RUN_AL_FUNC(gpOALDeleteAuxiliaryEffectSlots ( mlNumSlots, lTempSlot ));
	
	mpvSlots = new tSlotVector;
	mpvSlots->reserve(mlNumSlots);

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Creating High Level Effect Slots\n" );


	for ( int i = 0; i < mlNumSlots; i++ )
	{
		cOAL_EffectSlot *pSlot = new cOAL_EffectSlot(this, i);
		mpvSlots->push_back(pSlot);
	}

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Done creating Effect Slots\n" );

	
	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Creating Filter and Effect containers\n" );
	mplstEffectList = new tOALEffectList;
	mplstFilterList = new tOALFilterList;

	if (!mplstEffectList || !mplstFilterList)
	{
		LogMsg("",eOAL_LogVerbose_Low, eOAL_LogMsg_Error, "Error creating containers. Failed to initialize EFX.\n" );
		return false;
	}
	else
		LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Done creating containers\n" );

	mlNumSends = alNumSends;
	mbUsingThread = abUseThreading;

	// Launch updater thread
	if (mbUsingThread)
	{
		LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Launching Slot updater thread...\n" );

		mlThreadWaitTime = 1000/alSlotUpdateFreq;
        
#if SDL_VERSION_ATLEAST(2, 0, 0)
		mpUpdaterThread = SDL_CreateThread ( SlotUpdaterThread, "EFX Slot Updater", NULL );
#else
		mpUpdaterThread = SDL_CreateThread ( SlotUpdaterThread, NULL );
#endif
	}
	
	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "EFX succesfully initialized.\n" );

	return true;


}

void cOAL_EFXManager::Destroy()
{
	tSlotVectorIt vSlotIterator;
	tOALEffectListIt lstEffectIterator;
	tOALFilterListIt lstFilterIterator;

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Command, "Destroying EFX Manager...\n" );

	if ( mbUsingThread )							
	{
		LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Stopping Slot updater...\n" );
		mbUsingThread = false;
		SDL_WaitThread ( mpUpdaterThread, 0 );
		mpUpdaterThread = NULL;
	}

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Destroying Effect Slots...\n" );

	if (mpvSlots)
	{
		for ( vSlotIterator = mpvSlots->begin(); vSlotIterator != mpvSlots->end(); ++vSlotIterator )
		{
			(*vSlotIterator)->Reset();
			delete (*vSlotIterator);
		}
		mpvSlots->clear();
		delete mpvSlots;
		
		mpvSlots = NULL;
	}

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Destroying Effects...\n" );
	
	if (mplstEffectList)
	{
		for ( lstEffectIterator = mplstEffectList->begin(); lstEffectIterator != mplstEffectList->end(); ++lstEffectIterator )
		{
			delete (*lstEffectIterator);
		}
		mplstEffectList->clear();
		delete mplstEffectList;
		mplstEffectList = NULL;
	}

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "Destroying Filters...\n" );

	if (mplstFilterList)
	{
		for ( lstFilterIterator = mplstFilterList->begin(); lstFilterIterator != mplstFilterList->end(); ++lstFilterIterator )
		{
			delete (*lstFilterIterator);
		}
		mplstFilterList->clear();
		delete mplstFilterList;
		mplstFilterList = NULL;
	}

	LogMsg("",eOAL_LogVerbose_Medium, eOAL_LogMsg_Info, "EFX Manager successfully destroyed\n" );

}

//////////////////////////////////////////////////////////////

cOAL_Filter* cOAL_EFXManager::CreateFilter()
{
    cOAL_Filter* pFilter = new cOAL_Filter;

	if(pFilter && pFilter->GetStatus())
	{
		mplstFilterList->push_back(pFilter);
		return pFilter;
	}
	else
	{
		delete  pFilter ;
		pFilter = NULL;
		
		return NULL;
	}
}

////////////////////////////////////////////////////////////

cOAL_Effect_Reverb* cOAL_EFXManager::CreateReverbEffect()
{
	cOAL_Effect_Reverb* pEffect = new cOAL_Effect_Reverb;

	if (pEffect && pEffect->GetStatus())
	{
		mplstEffectList->push_back(pEffect);
		return pEffect;
	}
	else
	{
        delete pEffect;
		pEffect = NULL;
		
		return NULL;
	}
	
}

////////////////////////////////////////////////////////////

void cOAL_EFXManager::DestroyFilter ( cOAL_Filter* apFilter )
{
	if (apFilter == NULL)
		return;

	mplstFilterList->remove(apFilter);
	delete apFilter;
}

////////////////////////////////////////////////////////////

void cOAL_EFXManager::DestroyEffect ( cOAL_Effect *apEffect )
{
	if (apEffect == NULL)
		return;

	mplstEffectList->remove(apEffect);
	delete apEffect;
}

////////////////////////////////////////////////////////////

int cOAL_EFXManager::UseEffect ( cOAL_Effect *apEffect )
{
	if (apEffect == NULL)
		return -1;

	cOAL_EffectSlot* pSlot = NULL;
	for (int i = 0; i < mlNumSlots; ++i)
	{
		pSlot = (*mpvSlots)[i];
		if (pSlot->IsFree())
		{
			if (pSlot->AttachEffect(apEffect))
            	return i;
			else
			{
				pSlot->Reset();
			}
		}
	}
	return -1;
}

void cOAL_EFXManager::UpdateSlots()
{
	cOAL_EffectSlot* pSlot;
	for (int i = 0; i < mlNumSlots; ++i)
	{
		pSlot = (*mpvSlots)[i];
		pSlot->Lock();
		pSlot->Update();
		pSlot->Unlock();
	}
}

inline int cOAL_EFXManager::GetThreadWaitTime()
{
	return mlThreadWaitTime;
}

int SlotUpdaterThread ( void* alUnusedArg )
{
	cOAL_EFXManager* pEFXManager = gpDevice->GetEFXManager();
	
	int lWaitTime = pEFXManager->GetThreadWaitTime();

	while(pEFXManager->IsThreadAlive())
	{
		//	While the thread lives, perform the update
        pEFXManager->UpdateSlots();
		//	And rest a bit
		SDL_Delay ( lWaitTime );			
	}
	return 0;
}

