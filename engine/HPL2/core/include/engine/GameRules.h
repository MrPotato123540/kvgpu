/*
 * Copyright © 2027 kvgpu contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_GAME_RULES_H
#define HPL_GAME_RULES_H

namespace hpl {

	/**
	 * Where the engine of A Machine for Pigs behaves differently. The defaults
	 * are those of The Dark Descent. A game sets them before it creates the
	 * engine. See docs/HPL2_DIFFERENCES.md.
	 */
	struct cGameRules
	{
		cGameRules() : mfGravity(9.81f), mfMinStepHeight(0.025f), mbStopClearsVelocity(false),
			mbSquareIllumination(false), mbNewAnimations(false), mbNewModelLoader(false),
			mbNewMapAttributes(false) {}

		float mfGravity;				// m/s^2
		float mfMinStepHeight;			// characters climb nothing lower, m
		bool mbStopClearsVelocity;		// StopMovement() also forgets the last position
		bool mbSquareIllumination;		// illumination textures are scaled by amount * amount
		bool mbNewAnimations;			// loops blend from the last to the first key, events fire on a wrap
		bool mbNewModelLoader;			// Collada: nodes of Z-up models are rotated, nameless nodes use their id
		bool mbNewMapAttributes;		// maps store brightness, falloff, priority and active state
	};

	inline cGameRules& GameRules()
	{
		static cGameRules rules;
		return rules;
	}
}
#endif // HPL_GAME_RULES_H
