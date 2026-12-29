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


#include "LuxBench.h"

#include "LuxAreaNodes.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxPlayer.h"

#include "system/PerfProbe.h"
#if defined(HPL2_KVGPU)
#include "impl/LowLevelGraphicsKvGpu.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <sstream>

//-----------------------------------------------------------------------

namespace
{
	const float kEyeHeight = 1.7f;
	const size_t kMaxPathNodes = 15;

	bool ReadCount(std::istringstream& aStream, int alMin, int& alOut)
	{
		return (aStream >> alOut) && alOut >= alMin;
	}

	double Percentile(std::vector<double> avValues, double afPart)
	{
		if(avValues.empty()) return 0;
		std::sort(avValues.begin(), avValues.end());
		return avValues[static_cast<size_t>(afPart * (avValues.size() - 1) + 0.5)];
	}

#if defined(HPL2_KVGPU)
	const cKvGpuFrameStats& FrameStats()
	{
		return static_cast<cLowLevelGraphicsKvGpu*>(
			gpBase->mpEngine->GetGraphics()->GetLowLevel())->GetLastFrameStats();
	}
#endif
}

//-----------------------------------------------------------------------

cLuxBench::cLuxBench(const cLuxBenchSettings& aSettings)
	: mSettings(aSettings), mpFile(NULL)
{
	mvZoneSamples.resize(ePerfZone_LastEnum + 1);
}

cLuxBench::~cLuxBench()
{
	if(mpFile) fclose(mpFile);
}

//-----------------------------------------------------------------------

bool cLuxBench::ParseCommandLine(const tString& asCommandLine,
	cLuxBenchSettings& aSettings, tString& asError)
{
	std::istringstream stream(asCommandLine);
	tString sWord;
	while(stream >> sWord)
	{
		bool bOk = true;
		if(sWord == "--bench")			bOk = static_cast<bool>(stream >> aSettings.msMap);
		else if(sWord == "--csv")		bOk = static_cast<bool>(stream >> aSettings.msCsv);
		else if(sWord == "--frames")	bOk = ReadCount(stream, 1, aSettings.mlFrames);
		else if(sWord == "--warmup")	bOk = ReadCount(stream, 0, aSettings.mlWarmup);
		else if(sWord == "--updates")	bOk = ReadCount(stream, 0, aSettings.mlUpdatesPerFrame);
		else bOk = false;
		if(!bOk)
		{
			asError = "Bad benchmark argument: " + sWord +
				"\nUsage: --bench MAP --frames N --csv FILE [--warmup N] [--updates N]";
			return false;
		}
	}
	return aSettings.IsActive();
}

//-----------------------------------------------------------------------

void cLuxBench::CollectViewPoints()
{
	cLuxMap *pMap = gpBase->mpMapHandler->GetCurrentMap();
	for(int i = 0; i < pMap->GetPlayerStartNodeNum(); ++i)
	{
		cLuxNode_PlayerStart *pNode = pMap->GetPlayerStartNode(i);
		cViewPoint view;
		view.mvPos = pNode->GetPosition() + cVector3f(0, kEyeHeight, 0);
		view.mfYaw = pNode->GetAngle();
		mvViewPoints.push_back(view);
	}

	// Path nodes are where the level designer expects a character to stand.
	std::map<tString, cVector3f> mapNodes;
	tTempAiNodeList *pNodes = pMap->GetWorld()->GetAINodeList("Default");
	if(pNodes)
	{
		for(tTempAiNodeListIt it = pNodes->begin(); it != pNodes->end(); ++it)
			mapNodes[it->msName] = it->mvPos;
	}
	std::vector<cVector3f> vPositions;
	for(std::map<tString, cVector3f>::iterator it = mapNodes.begin(); it != mapNodes.end(); ++it)
		vPositions.push_back(it->second);
	const size_t lNum = std::min(kMaxPathNodes, vPositions.size());
	for(size_t i = 0; i < lNum; ++i)
	{
		cViewPoint view;
		view.mvPos = vPositions[i * vPositions.size() / lNum] + cVector3f(0, kEyeHeight, 0);
		view.mfYaw = 0;
		mvViewPoints.push_back(view);
	}
}

//-----------------------------------------------------------------------

bool cLuxBench::Run()
{
	if(gpBase->mpMapHandler->GetCurrentMap() == NULL)
	{
		Error("Benchmark: map '%s' did not load.\n", mSettings.msMap.c_str());
		fprintf(stderr, "bench: map '%s' did not load\n", mSettings.msMap.c_str());
		return false;
	}
	CollectViewPoints();
	if(mvViewPoints.empty())
	{
		fprintf(stderr, "bench: map '%s' has no player start\n", mSettings.msMap.c_str());
		return false;
	}
	if(!mSettings.msCsv.empty())
	{
		mpFile = fopen(mSettings.msCsv.c_str(), "w");
		if(mpFile == NULL)
		{
			fprintf(stderr, "bench: cannot write '%s'\n", mSettings.msCsv.c_str());
			return false;
		}
		fprintf(mpFile, "frame,view,total_us");
		for(int i = 0; i < ePerfZone_LastEnum; ++i)
			fprintf(mpFile, ",%s_us", cPerfProbe::GetZoneName(static_cast<ePerfZone>(i)));
#if defined(HPL2_KVGPU)
		fprintf(mpFile, ",%s", KvGpuFrameStatsCsvHeader());
#endif
		fprintf(mpFile, "\n");
	}

	cMath::Randomize(1);
	cPerfProbe::SetActive(true);
	gpBase->mpEngine->RunFixed(*this, mSettings.mlUpdatesPerFrame,
		mSettings.mlUpdatesPerFrame * gpBase->mpEngine->GetStepSize());
	cPerfProbe::SetActive(false);
	WriteSummary();
	return true;
}

//-----------------------------------------------------------------------

void cLuxBench::BeforeDraw(int alFrame)
{
	const int lFrame = std::max(alFrame - mSettings.mlWarmup, 0);
	const int lViews = static_cast<int>(mvViewPoints.size());
	const double fPath = static_cast<double>(lFrame) * lViews / mSettings.mlFrames;
	const int lView = std::min(static_cast<int>(fPath), lViews - 1);

	cCamera *pCamera = gpBase->mpPlayer->GetCamera();
	pCamera->SetPosition(mvViewPoints[lView].mvPos);
	pCamera->SetPitch(0);
	pCamera->SetYaw(mvViewPoints[lView].mfYaw +
		static_cast<float>((fPath - lView) * 2.0 * 3.14159265358979));
}

//-----------------------------------------------------------------------

bool cLuxBench::AfterFrame(int alFrame)
{
	double vZones[ePerfZone_LastEnum];
	cPerfProbe::TakeFrame(vZones);
	if(alFrame < mSettings.mlWarmup) return true;

	const int lFrame = alFrame - mSettings.mlWarmup;
	double fTotal = 0;
	for(int i = 0; i < ePerfZone_LastEnum; ++i)
	{
		fTotal += vZones[i];
		mvZoneSamples[i].push_back(vZones[i]);
	}
	mvZoneSamples[ePerfZone_LastEnum].push_back(fTotal);

	if(mpFile)
	{
		fprintf(mpFile, "%d,%d,%.1f", lFrame,
			static_cast<int>(static_cast<double>(lFrame) * mvViewPoints.size() / mSettings.mlFrames),
			fTotal);
		for(int i = 0; i < ePerfZone_LastEnum; ++i) fprintf(mpFile, ",%.1f", vZones[i]);
#if defined(HPL2_KVGPU)
		fputc(',', mpFile);
		KvGpuWriteFrameStatsCsv(mpFile, FrameStats());
#endif
		fprintf(mpFile, "\n");
	}
	return lFrame + 1 < mSettings.mlFrames;
}

//-----------------------------------------------------------------------

void cLuxBench::WriteSummary()
{
	printf("bench: map=%s frames=%d views=%d updates_per_frame=%d\n",
		mSettings.msMap.c_str(), mSettings.mlFrames,
		static_cast<int>(mvViewPoints.size()), mSettings.mlUpdatesPerFrame);
	printf("%-12s %10s %10s %10s\n", "zone", "mean_ms", "p50_ms", "p95_ms");
	for(int i = 0; i <= ePerfZone_LastEnum; ++i)
	{
		const std::vector<double>& vSamples = mvZoneSamples[i];
		double fSum = 0;
		for(size_t j = 0; j < vSamples.size(); ++j) fSum += vSamples[j];
		printf("%-12s %10.3f %10.3f %10.3f\n",
			i == ePerfZone_LastEnum ? "total" : cPerfProbe::GetZoneName(static_cast<ePerfZone>(i)),
			vSamples.empty() ? 0.0 : fSum / vSamples.size() / 1000.0,
			Percentile(vSamples, 0.5) / 1000.0, Percentile(vSamples, 0.95) / 1000.0);
	}
	fflush(stdout);
}

//-----------------------------------------------------------------------
