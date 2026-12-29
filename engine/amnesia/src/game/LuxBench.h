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


#ifndef LUX_BENCH_H
#define LUX_BENCH_H

#include "LuxBase.h"

#include <stdio.h>
#include <string>
#include <vector>

//----------------------------------------
// Command line:
//   --bench MAP --frames N --csv FILE [--warmup N] [--updates N] [--hz N]
//
// Loads MAP (name, or folder/name), then runs N frames with a fixed time step
// and a camera path that depends only on the map: every player start and up to
// 15 path nodes, one full turn at each. CSV holds one row per frame.
//----------------------------------------

struct cLuxBenchSettings
{
	cLuxBenchSettings() : mlFrames(600), mlWarmup(60), mlUpdatesPerFrame(2) {}

	bool IsActive() const { return !msMap.empty(); }

	tString msMap;
	tString msCsv;
	int mlFrames;
	int mlWarmup;
	int mlUpdatesPerFrame; // 60 Hz logic at 30 frames per second
};

class cLuxBench : public iEngineFixedRunCallback
{
public:
	explicit cLuxBench(const cLuxBenchSettings& aSettings);
	~cLuxBench();

	// False when the arguments start with --bench but are not usable.
	static bool ParseCommandLine(const tString& asCommandLine,
		cLuxBenchSettings& aSettings, tString& asError);

	bool Run();

	void BeforeDraw(int alFrame);
	bool AfterFrame(int alFrame);

private:
	struct cViewPoint { cVector3f mvPos; float mfYaw; };

	void CollectViewPoints();
	void WriteSummary();

	cLuxBenchSettings mSettings;
	std::vector<cViewPoint> mvViewPoints;
	std::vector<std::vector<double> > mvZoneSamples;
	FILE* mpFile;
};

#endif // LUX_BENCH_H
