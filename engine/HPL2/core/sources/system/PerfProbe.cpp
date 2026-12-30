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


#include "system/PerfProbe.h"

#include <chrono>

namespace hpl {

	namespace {
		typedef std::chrono::steady_clock tClock;
		const int kMaxDepth = 32;
		ePerfZone gvStack[kMaxDepth];
		int glDepth = 0;
		double gvMicroseconds[ePerfZone_LastEnum];
		tClock::time_point gLast;

		void Charge()
		{
			const tClock::time_point now = tClock::now();
			const ePerfZone zone = glDepth > 0
				? gvStack[(glDepth <= kMaxDepth ? glDepth : kMaxDepth) - 1]
				: ePerfZone_Other;
			gvMicroseconds[zone] +=
				std::chrono::duration<double, std::micro>(now - gLast).count();
			gLast = now;
		}
	}

	bool cPerfProbe::mbActive = false;

	const char* cPerfProbe::GetZoneName(ePerfZone aZone)
	{
		static const char* vNames[ePerfZone_LastEnum] = {
			"other", "logic", "physics", "skeleton", "particles", "sound",
			"visibility", "lights", "draw_prep", "gui", "backend", "idle" };
		return aZone >= 0 && aZone < ePerfZone_LastEnum ? vNames[aZone] : "";
	}

	void cPerfProbe::SetActive(bool abX)
	{
		mbActive = abX;
		glDepth = 0;
		for(int i = 0; i < ePerfZone_LastEnum; ++i) gvMicroseconds[i] = 0;
		gLast = tClock::now();
	}

	void cPerfProbe::TakeFrame(double* apZoneMicroseconds)
	{
		Charge();
		for(int i = 0; i < ePerfZone_LastEnum; ++i)
		{
			apZoneMicroseconds[i] = gvMicroseconds[i];
			gvMicroseconds[i] = 0;
		}
	}

	void cPerfProbe::Enter(ePerfZone aZone)
	{
		Charge();
		if(glDepth < kMaxDepth) gvStack[glDepth] = aZone;
		++glDepth;
	}

	void cPerfProbe::Leave()
	{
		Charge();
		if(glDepth > 0) --glDepth;
	}
}
