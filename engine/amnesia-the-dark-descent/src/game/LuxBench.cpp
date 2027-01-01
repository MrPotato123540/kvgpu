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
#include "LuxHelpFuncs.h"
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
#include <unistd.h>

//-----------------------------------------------------------------------

namespace
{
	const float kEyeHeight = 1.7f;
	const size_t kMaxPathNodes = 15;

	// Memory of this program in MB, 0 where the system does not say.
	double ResidentMegabytes()
	{
		FILE *pFile = fopen("/proc/self/statm", "r");
		if(pFile == NULL) return 0;
		long lTotal = 0, lResident = 0;
		if(fscanf(pFile, "%ld %ld", &lTotal, &lResident) != 2) lResident = 0;
		fclose(pFile);
		return lResident * (sysconf(_SC_PAGESIZE) / 1048576.0);
	}

	double MillisecondsSince(std::chrono::steady_clock::time_point aStart)
	{ return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - aStart).count(); }

	bool ReadMaps(std::istringstream& aStream, std::vector<tString>& avMaps)
	{
		tString sList, sMap;
		if(!(aStream >> sList)) return false;
		std::istringstream list(sList);
		while(std::getline(list, sMap, ',')) if(!sMap.empty()) avMaps.push_back(sMap);
		return !avMaps.empty();
	}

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
	: mSettings(aSettings), mpFile(NULL), mlMap(0), mlLoads(0), mlMapFrame(0),
	  mfLoadTime(0), mbFailed(false)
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
		if(sWord == "--bench")			bOk = ReadMaps(stream, aSettings.mvMaps);
		else if(sWord == "--csv")		bOk = static_cast<bool>(stream >> aSettings.msCsv);
		else if(sWord == "--frames")	bOk = ReadCount(stream, 1, aSettings.mlFrames);
		else if(sWord == "--warmup")	bOk = ReadCount(stream, 0, aSettings.mlWarmup);
		else if(sWord == "--updates")	bOk = ReadCount(stream, 0, aSettings.mlUpdatesPerFrame);
		else if(sWord == "--seconds")	bOk = ReadCount(stream, 0, aSettings.mlSeconds);
		else bOk = false;
		if(!bOk)
		{
			asError = "Bad benchmark argument: " + sWord +
				"\nUsage: --bench MAP[,MAP...] --frames N --csv FILE [--warmup N] [--updates N] [--seconds N]";
			return false;
		}
	}
	return aSettings.IsActive();
}

//-----------------------------------------------------------------------

void cLuxBench::CollectViewPoints()
{
	cLuxMap *pMap = gpBase->mpMapHandler->GetCurrentMap();
	mvViewPoints.clear();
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

bool cLuxBench::StartMap()
{
	const tString& sMap = mSettings.mvMaps[mlMap];
	++mlLoads;
	mlMapFrame = 0;
	for(size_t i = 0; i < mvZoneSamples.size(); ++i) mvZoneSamples[i].clear();
	if(gpBase->mpMapHandler->GetCurrentMap() == NULL)
	{
		Error("Benchmark: map '%s' did not load.\n", sMap.c_str());
		fprintf(stderr, "bench: map '%s' did not load\n", sMap.c_str());
		return false;
	}
	CollectViewPoints();
	if(mvViewPoints.empty())
	{
		fprintf(stderr, "bench: map '%s' has no player start\n", sMap.c_str());
		return false;
	}
	cMath::Randomize(1);
	return true;
}

//-----------------------------------------------------------------------

// Changes the map like a level door does, without the fade.
bool cLuxBench::NextMap()
{
	mlMap = (mlMap + 1) % mSettings.mvMaps.size();
	const tString sFile = cString::GetFileName(mSettings.mvMaps[mlMap]);
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	cPerfProbe::SetActive(false);
	gpBase->mpHelpFuncs->CleanupData();
	cLuxMap *pOld = gpBase->mpMapHandler->GetCurrentMap();
	cLuxMap *pNew = gpBase->mpMapHandler->LoadMap(sFile, true);
	gpBase->mpMapHandler->SetCurrentMap(pNew, true, true, "");
	gpBase->mpMapHandler->DestroyMap(pOld, false);
	mfLoadTime = MillisecondsSince(start);
	const bool bOk = StartMap();
	cPerfProbe::SetActive(true);
	return bOk;
}

//-----------------------------------------------------------------------

bool cLuxBench::Run()
{
	if(!StartMap()) return false;
	if(!mSettings.msCsv.empty())
	{
		mpFile = fopen(mSettings.msCsv.c_str(), "w");
		if(mpFile == NULL)
		{
			fprintf(stderr, "bench: cannot write '%s'\n", mSettings.msCsv.c_str());
			return false;
		}
		fprintf(mpFile, "load,map,frame,view,total_us");
		for(int i = 0; i < ePerfZone_LastEnum; ++i)
			fprintf(mpFile, ",%s_us", cPerfProbe::GetZoneName(static_cast<ePerfZone>(i)));
#if defined(HPL2_KVGPU)
		fprintf(mpFile, ",%s", KvGpuFrameStatsCsvHeader());
#endif
		fprintf(mpFile, "\n");
	}

	mStart = std::chrono::steady_clock::now();
	cPerfProbe::SetActive(true);
	gpBase->mpEngine->RunFixed(*this, mSettings.mlUpdatesPerFrame,
		mSettings.mlUpdatesPerFrame * gpBase->mpEngine->GetStepSize());
	cPerfProbe::SetActive(false);
	return !mbFailed;
}

//-----------------------------------------------------------------------

void cLuxBench::BeforeDraw(int)
{
	const int lFrame = std::max(mlMapFrame - mSettings.mlWarmup, 0);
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

bool cLuxBench::AfterFrame(int)
{
	double vZones[ePerfZone_LastEnum];
	cPerfProbe::TakeFrame(vZones);
	const int lFrame = mlMapFrame - mSettings.mlWarmup;
	++mlMapFrame;
	if(lFrame < 0) return true;

	double fTotal = 0;
	for(int i = 0; i < ePerfZone_LastEnum; ++i)
	{
		fTotal += vZones[i];
		mvZoneSamples[i].push_back(vZones[i]);
	}
	mvZoneSamples[ePerfZone_LastEnum].push_back(fTotal);

	if(mpFile)
	{
		fprintf(mpFile, "%d,%d,%d,%d,%.1f", mlLoads, static_cast<int>(mlMap), lFrame,
			static_cast<int>(static_cast<double>(lFrame) * mvViewPoints.size() / mSettings.mlFrames),
			fTotal);
		for(int i = 0; i < ePerfZone_LastEnum; ++i) fprintf(mpFile, ",%.1f", vZones[i]);
#if defined(HPL2_KVGPU)
		fputc(',', mpFile);
		KvGpuWriteFrameStatsCsv(mpFile, FrameStats());
#endif
		fprintf(mpFile, "\n");
	}
	const bool bTimeOver = mSettings.mlSeconds > 0 && MillisecondsSince(mStart) >= mSettings.mlSeconds * 1000.0;
	if(lFrame + 1 < mSettings.mlFrames && !bTimeOver) return true;

	WriteSummary();
	if(bTimeOver || (mSettings.mlSeconds == 0 && mlMap + 1 == mSettings.mvMaps.size())) return false;
	mbFailed = !NextMap();
	return !mbFailed;
}

//-----------------------------------------------------------------------

void cLuxBench::WriteSummary()
{
	printf("bench: map=%s frames=%d views=%d updates_per_frame=%d load=%d load_ms=%.0f memory_mb=%.0f\n",
		mSettings.mvMaps[mlMap].c_str(), static_cast<int>(mvZoneSamples[0].size()),
		static_cast<int>(mvViewPoints.size()), mSettings.mlUpdatesPerFrame, mlLoads, mfLoadTime, ResidentMegabytes());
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
