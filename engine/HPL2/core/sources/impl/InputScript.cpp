/*
 * Copyright © 2026 kvgpu contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */


#include "impl/InputScript.h"

#include "impl/SDLCompat.h"
#include "system/LowLevelSystem.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace hpl {

	namespace {
		enum eStep { eStep_Key, eStep_Move, eStep_Click };
		struct cStep { long mlUpdate; eStep mType; SDL_Scancode mKey; int mlX, mlY; };

		std::vector<cStep> LoadScript()
		{
			std::vector<cStep> vSteps;
			const char* pPath = getenv("KVGPU_INPUT_SCRIPT");
			if(pPath == NULL || *pPath == '\0') return vSteps;
			std::ifstream file(pPath);
			if(!file) Error("Cannot read input script '%s'.\n", pPath);
			long lUpdate;
			std::string sKey;
			while(file >> lUpdate && std::getline(file >> std::ws, sKey))
			{
				cStep step = { lUpdate, eStep_Key, SDL_SCANCODE_UNKNOWN, 0, 0 };
				if(sscanf(sKey.c_str(), "Move %d %d", &step.mlX, &step.mlY) == 2) step.mType = eStep_Move;
				else if(sKey == "Click") step.mType = eStep_Click;
				else step.mKey = SDL_GetScancodeFromName(sKey.c_str());
				if(step.mType == eStep_Key && step.mKey == SDL_SCANCODE_UNKNOWN)
					Error("Input script: unknown key '%s'.\n", sKey.c_str());
				else
					vSteps.push_back(step);
			}
			return vSteps;
		}

		void PushKey(SDL_Scancode aKey, bool abDown)
		{
			SDL_Event event;
			memset(&event, 0, sizeof(event));
			event.type = abDown ? SDL_KEYDOWN : SDL_KEYUP;
			event.key.state = abDown ? SDL_PRESSED : SDL_RELEASED;
			event.key.keysym.scancode = aKey;
			event.key.keysym.sym = SDL_GetKeyFromScancode(aKey);
			SDL_PushEvent(&event);
		}

		void PushStep(const cStep& aStep, bool abDown)
		{
			if(aStep.mType == eStep_Key) return PushKey(aStep.mKey, abDown);
			SDL_Event event;
			memset(&event, 0, sizeof(event));
			if(aStep.mType == eStep_Click)
			{
				event.type = abDown ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
				event.button.state = abDown ? SDL_PRESSED : SDL_RELEASED;
				event.button.button = SDL_BUTTON_LEFT;
			}
			else if(abDown)
			{
				event.type = SDL_MOUSEMOTION;
				event.motion.xrel = aStep.mlX;
				event.motion.yrel = aStep.mlY;
			}
			else return;
			SDL_PushEvent(&event);
		}
	}

	bool InputScriptIsActive()
	{
		const char* pPath = getenv("KVGPU_INPUT_SCRIPT");
		return pPath != NULL && *pPath != '\0';
	}

	void InputScriptUpdate()
	{
		static const std::vector<cStep> vSteps = LoadScript();
		static long lUpdate = 0;
		const long kHoldUpdates = 4;
		for(size_t i = 0; i < vSteps.size(); ++i)
		{
			if(vSteps[i].mlUpdate == lUpdate)
			{
				const cStep& step = vSteps[i];
				Log("Input script: %s at update %ld\n", step.mType == eStep_Key ? SDL_GetScancodeName(step.mKey) :
					step.mType == eStep_Move ? "Move" : "Click", lUpdate);
				PushStep(step, true);
			}
			else if(vSteps[i].mlUpdate + kHoldUpdates == lUpdate) PushStep(vSteps[i], false);
		}
		++lUpdate;
	}
}
