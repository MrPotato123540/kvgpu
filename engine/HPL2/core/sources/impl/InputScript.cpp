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

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace hpl {

	namespace {
		struct cStep { long mlUpdate; SDL_Scancode mKey; };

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
				cStep step = { lUpdate, SDL_GetScancodeFromName(sKey.c_str()) };
				if(step.mKey == SDL_SCANCODE_UNKNOWN)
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
				Log("Input script: %s at update %ld\n", SDL_GetScancodeName(vSteps[i].mKey), lUpdate);
				PushKey(vSteps[i].mKey, true);
			}
			else if(vSteps[i].mlUpdate + kHoldUpdates == lUpdate) PushKey(vSteps[i].mKey, false);
		}
		++lUpdate;
	}
}
