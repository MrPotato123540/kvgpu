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


#ifndef HPL_PERF_PROBE_H
#define HPL_PERF_PROBE_H

#include <stdint.h>

namespace hpl {

	// Where main-thread time goes. Zones nest; each microsecond is charged to
	// the innermost open zone only, so the zones of a frame add up to its total.
	enum ePerfZone
	{
		ePerfZone_Other,		// Outside every other zone
		ePerfZone_Logic,		// Game code and scripts
		ePerfZone_Physics,
		ePerfZone_Skeleton,		// Animation, bones and CPU skinning
		ePerfZone_Particles,
		ePerfZone_Sound,
		ePerfZone_Visibility,	// Culling and render-list building
		ePerfZone_Lights,		// Per-frame and per-object light selection
		ePerfZone_DrawPrep,		// Renderer work that turns objects into draws
		ePerfZone_Gui,
		ePerfZone_Backend,		// Inside the graphics backend
		ePerfZone_Idle,			// Nothing to do before the next logic step
		ePerfZone_LastEnum
	};

	class cPerfProbe
	{
	public:
		static const char* GetZoneName(ePerfZone aZone);

		static void SetActive(bool abX);
		static bool IsActive() { return mbActive; }

		// Closes the current frame: writes microseconds per zone and restarts.
		static void TakeFrame(double* apZoneMicroseconds);

		static void Enter(ePerfZone aZone);
		static void Leave();
	private:
		static bool mbActive;
	};

	class cPerfScope
	{
	public:
		explicit cPerfScope(ePerfZone aZone) : mbEntered(cPerfProbe::IsActive())
		{ if(mbEntered) cPerfProbe::Enter(aZone); }
		~cPerfScope() { if(mbEntered) cPerfProbe::Leave(); }
	private:
		cPerfScope(const cPerfScope&);
		cPerfScope& operator=(const cPerfScope&);
		bool mbEntered;
	};
}
#endif // HPL_PERF_PROBE_H
