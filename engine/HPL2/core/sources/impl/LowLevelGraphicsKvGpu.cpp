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

#include "impl/LowLevelGraphicsKvGpu.h"
#include "graphics/TriangleOrder.h"
#include "system/PerfProbe.h"

#include "graphics/Bitmap.h"
#include "impl/SDLCompat.h"
#include "impl/SDLFontData.h"
#include "impl/VertexBufferKvGpu.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdlib.h>

namespace hpl {

	namespace {
		bool MakeOrtho(cMatrixf& aMatrix, float afLeft, float afRight,
			float afBottom, float afTop, float afNear, float afFar)
		{
			const float w = afRight - afLeft, h = afTop - afBottom, d = afFar - afNear;
			if(w == 0 || h == 0 || d == 0) return false;
			aMatrix = cMatrixf::Identity;
			aMatrix.m[0][0] = 2.0f / w;
			aMatrix.m[1][1] = 2.0f / h;
			aMatrix.m[2][2] = -2.0f / d;
			aMatrix.m[0][3] = -(afRight + afLeft) / w;
			aMatrix.m[1][3] = -(afTop + afBottom) / h;
			aMatrix.m[2][3] = -(afFar + afNear) / d;
			return true;
		}

		cVector3f TransformPoint(const cMatrixf& a, const cVector3f& p)
		{
			return cVector3f(
				a.m[0][0] * p.x + a.m[0][1] * p.y + a.m[0][2] * p.z + a.m[0][3],
				a.m[1][0] * p.x + a.m[1][1] * p.y + a.m[1][2] * p.z + a.m[1][3],
				a.m[2][0] * p.x + a.m[2][1] * p.y + a.m[2][2] * p.z + a.m[2][3]);
		}

		cKvGpuRect Intersect(const cKvGpuRect& a, const cKvGpuRect& b)
		{
			const int x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
			const int x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
			return cKvGpuRect(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
		}
	}

	//-----------------------------------------------------------------------

	cLowLevelGraphicsKvGpu::cLowLevelGraphicsKvGpu(iKvGpuDevice* apDevice)
		: mpDevice(apDevice), mpWindow(NULL), mbHasDesktop(false), mbInitialized(false),
		  mbFullscreen(false), mfGammaCorrection(1.0f), mvScreenSize(1280, 720),
		  mvScreenSizeFloat(1280, 720), mfClearDepth(1.0f),
		  mpCurrentFrameBuffer(NULL), mvFrameBufferPos(0),
		  mvFrameBufferSize(1280, 720), mbScissorActive(false), mvScissorPos(0),
		  mvScissorSize(0), mpCurrentProgram(NULL),
		  mLastProgram(eKvGpuProgram_Unsupported), mlFrame(0), mpStatsFile(NULL)
	{
		for(int i = 0; i < 4; ++i) mvClearColor[i] = 0;
		for(int i = 0; i < kMaxClipPlanes; ++i) mvClipPlaneActive[i] = false;
		for(int i = 0; i < eMatrix_LastEnum; ++i) mvMatrices[i].mMatrix = cMatrixf::Identity;
		for(int i = 0; i < cKvGpuDrawCall::kMaxTextures; ++i)
		{
			mvTextures[i] = NULL;
			mvLastTextures[i] = 0;
		}
	}

	cLowLevelGraphicsKvGpu::~cLowLevelGraphicsKvGpu()
	{
		if(mpStatsFile) fclose(mpStatsFile);
		delete mpDevice;
		if(mpWindow) SDL_DestroyWindow(mpWindow);
	}

	void cLowLevelGraphicsKvGpu::ReportUnsupported(const char* apOperation)
	{
		// The argument is a literal at every call site, one log line each.
		if(std::find(mvReported.begin(), mvReported.end(), apOperation) != mvReported.end()) return;
		mvReported.push_back(apOperation);
		Log("[kvgpu] Unsupported: %s (logged once)\n", apOperation);
	}

	//-----------------------------------------------------------------------
	// Setup
	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsKvGpu::Init(int alWidth, int alHeight, int alDisplay,
		int alBpp, int abFullscreen, int alMultisampling,
		eGpuProgramFormat aGpuProgramFormat, const tString& asWindowCaption,
		const cVector2l& avWindowPos)
	{
		(void)alDisplay; (void)alBpp; (void)alMultisampling;
		(void)aGpuProgramFormat; (void)avWindowPos;
		if(mpDevice == NULL) return false;
		if(alWidth > 0 && alHeight > 0) mvScreenSize = cVector2l(alWidth, alHeight);
		mvScreenSizeFloat = cVector2f((float)mvScreenSize.x, (float)mvScreenSize.y);
		mvFrameBufferSize = mvScreenSize;
		mbFullscreen = abFullscreen != 0;

		// SDL only delivers input to a window. Nothing is drawn through it here.
		mpWindow = SDL_CreateWindow(asWindowCaption.c_str(), SDL_WINDOWPOS_UNDEFINED,
			SDL_WINDOWPOS_UNDEFINED, mvScreenSize.x, mvScreenSize.y, SDL_WINDOW_SHOWN);
		if(mpWindow == NULL)
			Log("[kvgpu] No SDL window (%s); running without one.\n", SDL_GetError());

		const char* pDriver = SDL_GetCurrentVideoDriver();
		mbHasDesktop = mpWindow && pDriver && (strcmp(pDriver, "x11") == 0 || strcmp(pDriver, "wayland") == 0) &&
			strcmp(mpDevice->GetName(), "null") != 0;
		mbInitialized = mpDevice->Init(static_cast<uint32_t>(mvScreenSize.x),
			static_cast<uint32_t>(mvScreenSize.y));
		Log("[kvgpu] Device '%s', display %dx%d: %s\n", mpDevice->GetName(),
			mvScreenSize.x, mvScreenSize.y, mbInitialized ? "ready" : "failed");

		const char* pStats = getenv("KVGPU_STATS_CSV");
		if(mbInitialized && pStats && *pStats)
		{
			mpStatsFile = fopen(pStats, "w");
			if(mpStatsFile == NULL) Error("[kvgpu] Cannot write '%s'.\n", pStats);
			else
			{
				cPerfProbe::SetActive(true);
				fprintf(mpStatsFile, "frame");
				for(int i = 0; i < ePerfZone_LastEnum; ++i) fprintf(mpStatsFile, ",%s_us", cPerfProbe::GetZoneName(static_cast<ePerfZone>(i)));
				fprintf(mpStatsFile, ",%s", KvGpuFrameStatsCsvHeader());
				fprintf(mpStatsFile, "\n");
			}
		}
		return mbInitialized;
	}

	eGpuProgramFormat cLowLevelGraphicsKvGpu::GetGpuProgramFormat() { return eGpuProgramFormat_CG; }

	int cLowLevelGraphicsKvGpu::GetCaps(eGraphicCaps aType)
	{
		switch(aType)
		{
		case eGraphicCaps_VertexBufferObject:
		case eGraphicCaps_RenderToTexture:
		case eGraphicCaps_TwoSideStencil:
		case eGraphicCaps_TextureCompression:
		case eGraphicCaps_TextureCompression_DXTC:
		case eGraphicCaps_PackedDepthStencil:
		case eGraphicCaps_PolygonOffset:
		case eGraphicCaps_ShaderModel_2:
		case eGraphicCaps_ShaderModel_3:
		case eGraphicCaps_RenderTargetTextureYOriginTop:
			return 1;
		case eGraphicCaps_MaxTextureImageUnits: return cKvGpuDrawCall::kMaxTextures;
		case eGraphicCaps_MaxTextureCoordUnits: return 1;
		case eGraphicCaps_MaxUserClipPlanes: return 4;
		case eGraphicCaps_MaxDrawBuffers:
		case eGraphicCaps_MaxColorRenderTargets: return 1;
		default: return 0;
		}
	}

	void cLowLevelGraphicsKvGpu::ShowCursor(bool abX) { SDL_ShowCursor(abX ? SDL_ENABLE : SDL_DISABLE); }
	void cLowLevelGraphicsKvGpu::SetWindowGrab(bool abX)
	{ if(mpWindow) SDL_SetWindowGrab(mpWindow, abX ? SDL_TRUE : SDL_FALSE); }
	void cLowLevelGraphicsKvGpu::SetRelativeMouse(bool abX)
	{ SDL_SetRelativeMouseMode(abX ? SDL_TRUE : SDL_FALSE); }
	void cLowLevelGraphicsKvGpu::SetWindowCaption(const tString& asName)
	{ if(mpWindow) SDL_SetWindowTitle(mpWindow, asName.c_str()); }
	// Without a window system there is nothing to lose focus to.
	bool cLowLevelGraphicsKvGpu::GetWindowMouseFocus()
	{ return !mbHasDesktop || (SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_MOUSE_FOCUS); }
	bool cLowLevelGraphicsKvGpu::GetWindowInputFocus()
	{ return !mbHasDesktop || (SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_INPUT_FOCUS); }
	bool cLowLevelGraphicsKvGpu::GetWindowIsVisible() { return true; }
	int cLowLevelGraphicsKvGpu::GetMultisampling() { return 0; }
	cVector2f cLowLevelGraphicsKvGpu::GetScreenSizeFloat() { return mvScreenSizeFloat; }
	const cVector2l& cLowLevelGraphicsKvGpu::GetScreenSizeInt() { return mvScreenSize; }
	bool cLowLevelGraphicsKvGpu::SetDisplayMode(const cVideoMode& aVideoMode, bool abFullscreen)
	{
		(void)abFullscreen;
		return aVideoMode.mvScreenSize == mvScreenSize;
	}
	bool cLowLevelGraphicsKvGpu::GetFullscreenModeActive() { return mbFullscreen; }
	void cLowLevelGraphicsKvGpu::SetVsyncActive(bool abX, bool abAdaptive) { (void)abX; (void)abAdaptive; }
	void cLowLevelGraphicsKvGpu::SetMultisamplingActive(bool abX) { (void)abX; }
	void cLowLevelGraphicsKvGpu::SetGammaCorrection(float afX) { mfGammaCorrection = afX; }
	float cLowLevelGraphicsKvGpu::GetGammaCorrection() { return mfGammaCorrection; }

	//-----------------------------------------------------------------------
	// Data creation
	//-----------------------------------------------------------------------

	iFontData* cLowLevelGraphicsKvGpu::CreateFontData(const tString& asName)
	{ return hplNew(cSDLFontData, (asName, this)); }
	iGpuProgram* cLowLevelGraphicsKvGpu::CreateGpuProgram(const tString& asName)
	{ return hplNew(cGpuProgramKvGpu, (asName, this)); }
	iGpuShader* cLowLevelGraphicsKvGpu::CreateGpuShader(const tString& asName, eGpuShaderType aType)
	{ return hplNew(cGpuShaderKvGpu, (asName, aType)); }
	iTexture* cLowLevelGraphicsKvGpu::CreateTexture(const tString& asName, eTextureType aType, eTextureUsage aUsage)
	{ return hplNew(cTextureKvGpu, (asName, _W(""), aType, aUsage, this)); }
	iVertexBuffer* cLowLevelGraphicsKvGpu::CreateVertexBuffer(eVertexBufferType aType,
		eVertexBufferDrawType aDrawType, eVertexBufferUsageType aUsageType,
		int alReserveVtxSize, int alReserveIdxSize)
	{
		return hplNew(cVertexBufferKvGpu, (this, aType, aDrawType, aUsageType,
			alReserveVtxSize, alReserveIdxSize));
	}
	iFrameBuffer* cLowLevelGraphicsKvGpu::CreateFrameBuffer(const tString& asName)
	{ return hplNew(cFrameBufferKvGpu, (asName, this)); }
	iDepthStencilBuffer* cLowLevelGraphicsKvGpu::CreateDepthStencilBuffer(
		const cVector2l& avSize, int alDepthBits, int alStencilBits)
	{ return hplNew(cDepthStencilBufferKvGpu, (avSize, alDepthBits, alStencilBits)); }
	iOcclusionQuery* cLowLevelGraphicsKvGpu::CreateOcclusionQuery()
	{ return hplNew(cOcclusionQueryKvGpu, ()); }

	uint32_t cLowLevelGraphicsKvGpu::CreateDeviceTexture(const cKvGpuTextureDesc& aDesc,
		const cKvGpuTextureLevel* apLevels, uint64_t alBytes)
	{
		if(!mbInitialized) return 0;
		if(alBytes > 0) ++mStats.mlTextureUploads;
		mStats.mlTextureUploadBytes += alBytes;
		return mpDevice->CreateTexture(aDesc, apLevels);
	}

	void cLowLevelGraphicsKvGpu::UpdateDeviceTexture(uint32_t alTexture, uint32_t alLevel,
		const cKvGpuRect& aRect, const void* apRgba)
	{
		const uint32_t pitch = static_cast<uint32_t>(aRect.w) * 4u;
		++mStats.mlTextureUploads;
		mStats.mlTextureUploadBytes += static_cast<uint64_t>(pitch) * aRect.h;
		mpDevice->UpdateTexture(alTexture, alLevel, aRect, apRgba, pitch);
	}

	void cLowLevelGraphicsKvGpu::DestroyDeviceTexture(uint32_t alTexture)
	{ if(alTexture) mpDevice->DestroyTexture(alTexture); }

	bool cLowLevelGraphicsKvGpu::CreateForwardMesh(cKvGpuMesh& aMesh,
		const cKvGpuVertex* apVertices, unsigned int alVertexCount,
		const uint16_t* apIndices, unsigned int alIndexCount)
	{
		if(!mbInitialized || aMesh.mlId != 0) return false;
		// The device gets the triangles a second time, in an order that lets the
		// GPU transform fewer vertices. DrawForwardMesh() chooses.
		// KVGPU_TRIANGLES=file keeps the order of the files, to compare.
		static const char* const pOrder = getenv("KVGPU_TRIANGLES");
		static const bool bKeep = pOrder != NULL && strcmp(pOrder, "file") == 0;
		std::vector<uint16_t> vOrdered, vIndices(apIndices, apIndices + alIndexCount);
		if(alIndexCount % 3 == 0 && !bKeep) OrderTriangles(apIndices, alIndexCount, alVertexCount, vOrdered);
		aMesh.mlOrderedIndex = 0;
		if(!vOrdered.empty() && CountTransformedVertices(&vOrdered[0], alIndexCount, alVertexCount) <
			CountTransformedVertices(apIndices, alIndexCount, alVertexCount))
		{
			aMesh.mlOrderedIndex = (alIndexCount + 31) / 32 * 32;
			vIndices.resize(aMesh.mlOrderedIndex, 0);
			vIndices.insert(vIndices.end(), vOrdered.begin(), vOrdered.end());
		}
		aMesh.mlId = mpDevice->CreateMesh(apVertices, alVertexCount, &vIndices[0], static_cast<uint32_t>(vIndices.size()));
		if(aMesh.mlId == 0) return false;
		aMesh.mvVertices.assign(apVertices, apVertices + alVertexCount);
		aMesh.mvIndices.assign(apIndices, apIndices + alIndexCount);
		++mStats.mlMeshUploads;
		mStats.mlMeshUploadBytes += static_cast<uint64_t>(alVertexCount) * sizeof(cKvGpuVertex) +
			static_cast<uint64_t>(vIndices.size()) * sizeof(uint16_t);
		return true;
	}

	bool cLowLevelGraphicsKvGpu::RetireForwardMesh(cKvGpuMesh& aMesh)
	{
		if(aMesh.mlId) mpDevice->DestroyMesh(aMesh.mlId);
		aMesh.mlId = 0;
		return true;
	}

	//-----------------------------------------------------------------------
	// Frame buffer
	//-----------------------------------------------------------------------

	cVector2l cLowLevelGraphicsKvGpu::GetTargetSize() const
	{ return mpCurrentFrameBuffer ? mpCurrentFrameBuffer->GetSize() : mvScreenSize; }

	void cLowLevelGraphicsKvGpu::ClearFrameBuffer(tClearFrameBufferFlag aFlags)
	{
		const cVector2l size = GetTargetSize();
		cKvGpuRect rect(0, 0, size.x, size.y);
		if(mbScissorActive)
			rect = Intersect(rect, cKvGpuRect(mvScissorPos.x, mvScissorPos.y,
				std::max(0, mvScissorSize.x), std::max(0, mvScissorSize.y)));
		const bool color = (aFlags & eClearFrameBufferFlag_Color) != 0;
		const bool depth = (aFlags & eClearFrameBufferFlag_Depth) != 0;
		if(rect.w == 0 || rect.h == 0 || (!color && !depth)) return;
		++mStats.mlClears;
		mpDevice->Clear(rect, color, mvClearColor, depth, mfClearDepth);
	}

	void cLowLevelGraphicsKvGpu::SetClearColor(const cColor& aCol)
	{ mvClearColor[0] = aCol.r; mvClearColor[1] = aCol.g; mvClearColor[2] = aCol.b; mvClearColor[3] = aCol.a; }
	void cLowLevelGraphicsKvGpu::SetClearDepth(float afDepth) { mfClearDepth = afDepth; }
	void cLowLevelGraphicsKvGpu::SetClearStencil(int alVal) { (void)alVal; }
	// The picture is complete. The GPU can draw it while the CPU runs the game
	// logic, which comes before SwapBuffers().
	void cLowLevelGraphicsKvGpu::FlushRendering()
	{
		cPerfScope perfScope(ePerfZone_Backend);
		mpDevice->Flush();
	}
	void cLowLevelGraphicsKvGpu::WaitAndFinishRendering() { mpDevice->WaitIdle(); }

	void cLowLevelGraphicsKvGpu::SwapBuffers()
	{
		cPerfScope perfScope(ePerfZone_Backend);
		if(mpCurrentFrameBuffer) SetCurrentFrameBuffer(NULL);
		mpDevice->Present();
		ShowInWindow();
		DumpFrame();
		MeasureTimes();
		WriteStats();
		mLastStats = mStats;
		mStats.Reset();
		++mlFrame;
	}

	// The board shows pictures through its display controller. On a PC with a
	// desktop, where a software model draws, they are copied to the window.
	void cLowLevelGraphicsKvGpu::ShowInWindow()
	{
		if(!mbHasDesktop) return;
		SDL_Surface* pWindow = SDL_GetWindowSurface(mpWindow);
		if(pWindow == NULL) return;
		mvWindowPixels.resize(static_cast<size_t>(mvScreenSize.x) * mvScreenSize.y * 4);
		if(!mpDevice->ReadPresented(&mvWindowPixels[0], cKvGpuRect(0, 0, mvScreenSize.x, mvScreenSize.y))) return;
		SDL_Surface* pPicture = SDL_CreateRGBSurfaceFrom(&mvWindowPixels[0], mvScreenSize.x, mvScreenSize.y, 32,
			mvScreenSize.x * 4, 0x000000ffu, 0x0000ff00u, 0x00ff0000u, 0);
		if(pPicture == NULL) return;
		SDL_BlitScaled(pPicture, NULL, pWindow, NULL);
		SDL_FreeSurface(pPicture);
		SDL_UpdateWindowSurface(mpWindow);
	}

	// KVGPU_DUMP="DIRECTORY EVERY": writes every nth picture as a PPM file, on a
	// compare device one per part into DIRECTORY/PART.
	void cLowLevelGraphicsKvGpu::DumpFrame()
	{
		static const char* pSetting = getenv("KVGPU_DUMP");
		if(pSetting == NULL || *pSetting == 0) return;
		const tString sSetting(pSetting);
		const size_t lSpace = sSetting.find(' ');
		const unsigned long long lEvery = lSpace == tString::npos ? 1 : strtoull(pSetting + lSpace, NULL, 10);
		if(lEvery == 0 || mlFrame % lEvery != 0) return;
		std::vector<unsigned char> vPixels(static_cast<size_t>(mvScreenSize.x) * mvScreenSize.y * 4);
		char sName[32];
		snprintf(sName, sizeof(sName), "/%05llu.ppm", (unsigned long long)mlFrame);
		for(size_t lPart = 0; lPart == 0 || mpDevice->GetPart(lPart) != NULL; ++lPart)
		{
			iKvGpuDevice* pPart = mpDevice->GetPart(lPart);
			iKvGpuDevice* pDevice = pPart ? pPart : mpDevice;
			if(!pDevice->ReadPresented(&vPixels[0], cKvGpuRect(0, 0, mvScreenSize.x, mvScreenSize.y))) return;
			const tString sPath = sSetting.substr(0, lSpace) + (pPart ? tString("/") + pPart->GetName() : tString()) + sName;
			FILE* pFile = fopen(sPath.c_str(), "wb");
			if(pFile == NULL) return;
			fprintf(pFile, "P6 %d %d 255\n", mvScreenSize.x, mvScreenSize.y);
			for(size_t i = 0; i < vPixels.size(); i += 4) fwrite(&vPixels[i], 1, 3, pFile);
			fclose(pFile);
		}
	}

	void cLowLevelGraphicsKvGpu::MeasureTimes()
	{
		const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
		mStats.mlFrameTime = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(now - mLastPresent).count());
		mLastPresent = now;
		cKvGpuTimes times;
		if(!mpDevice->GetTimes(times)) return;
		mStats.mlGpuWait = static_cast<uint32_t>(times.mlGpuWait - mLastTimes.mlGpuWait);
		mStats.mlScreenWait = static_cast<uint32_t>(times.mlScreenWait - mLastTimes.mlScreenWait);
		for(int i = 0; i < cKvGpuTimes::kCounters; ++i) mStats.mvCounters[i] = times.mvCounters[i] - mLastTimes.mvCounters[i];
		mLastTimes = times;
	}

	void cLowLevelGraphicsKvGpu::WriteStats()
	{
		if(mpStatsFile == NULL) return;
		double vZones[ePerfZone_LastEnum];
		cPerfProbe::TakeFrame(vZones);
		fprintf(mpStatsFile, "%llu", (unsigned long long)mlFrame);
		for(int i = 0; i < ePerfZone_LastEnum; ++i) fprintf(mpStatsFile, ",%.1f", vZones[i]);
		fputc(',', mpStatsFile);
		KvGpuWriteFrameStatsCsv(mpStatsFile, mStats);
		fprintf(mpStatsFile, "\n");
	}

	bool cLowLevelGraphicsKvGpu::BeginResourceRetirementBatch()
	{ mpDevice->WaitIdle(); return true; }
	void cLowLevelGraphicsKvGpu::EndResourceRetirementBatch() {}

	void cLowLevelGraphicsKvGpu::CopyFrameBufferToTexure(iTexture* apTex,
		const cVector2l& avPos, const cVector2l& avSize, const cVector2l& avTexOffset)
	{
		cTextureKvGpu* pTexture = dynamic_cast<cTextureKvGpu*>(apTex);
		const cVector2l size = avSize.x < 0 || avSize.y < 0 ? mvFrameBufferSize - avPos : avSize;
		if(pTexture == NULL || size.x <= 0 || size.y <= 0)
		{ ReportUnsupported("CopyFrameBufferToTexure arguments"); return; }
		++mStats.mlCopies;
		mpDevice->CopyTarget(pTexture->GetDeviceTexture(),
			cKvGpuRect(mvFrameBufferPos.x + avPos.x, mvFrameBufferPos.y + avPos.y, size.x, size.y),
			avTexOffset.x, avTexOffset.y, false);
	}

	bool cLowLevelGraphicsKvGpu::CopyPresentedFrameBufferToTexture(iTexture* apTex,
		const cVector2l& avPos, const cVector2l& avSize, const cVector2l& avTexOffset)
	{
		cTextureKvGpu* pTexture = dynamic_cast<cTextureKvGpu*>(apTex);
		const cVector2l size = avSize.x < 0 || avSize.y < 0 ? mvScreenSize - avPos : avSize;
		if(pTexture == NULL || size.x <= 0 || size.y <= 0) return false;
		++mStats.mlCopies;
		mpDevice->CopyTarget(pTexture->GetDeviceTexture(),
			cKvGpuRect(avPos.x, avPos.y, size.x, size.y), avTexOffset.x, avTexOffset.y, true);
		return true;
	}

	cBitmap* cLowLevelGraphicsKvGpu::CopyFrameBufferToBitmap(const cVector2l& avScreenPos,
		const cVector2l& avScreenSize)
	{
		const cVector2l size = avScreenSize.x < 0 || avScreenSize.y < 0 ? mvScreenSize - avScreenPos : avScreenSize;
		if(avScreenPos.x < 0 || avScreenPos.y < 0 || size.x <= 0 || size.y <= 0) return NULL;
		cBitmap* pBitmap = hplNew(cBitmap, ());
		pBitmap->CreateData(cVector3l(size.x, size.y, 1), ePixelFormat_RGBA, 0, 0);
		if(!mpDevice->ReadPresented(pBitmap->GetData(0, 0)->mpData,
			cKvGpuRect(avScreenPos.x, avScreenPos.y, size.x, size.y)))
		{
			hplDelete(pBitmap);
			return NULL;
		}
		return pBitmap;
	}

	void cLowLevelGraphicsKvGpu::SetCurrentFrameBuffer(iFrameBuffer* apFrameBuffer,
		const cVector2l& avPos, const cVector2l& avSize)
	{
		cFrameBufferKvGpu* pBuffer = dynamic_cast<cFrameBufferKvGpu*>(apFrameBuffer);
		if(apFrameBuffer != NULL && (pBuffer == NULL || !pBuffer->CompileAndValidate()))
		{ ReportUnsupported("SetCurrentFrameBuffer target"); return; }
		const cVector2l target = apFrameBuffer ? apFrameBuffer->GetSize() : mvScreenSize;
		if(mpCurrentFrameBuffer != apFrameBuffer)
		{
			++mStats.mlTargetChanges;
			mpDevice->SetTarget(pBuffer ? pBuffer->GetDeviceTexture() : 0);
		}
		mpCurrentFrameBuffer = apFrameBuffer;
		mvFrameBufferPos = avPos;
		mvFrameBufferSize = avSize.x < 0 || avSize.y < 0 ? target : avSize;
	}

	iFrameBuffer* cLowLevelGraphicsKvGpu::GetCurrentFrameBuffer() { return mpCurrentFrameBuffer; }
	void cLowLevelGraphicsKvGpu::SetFrameBufferDrawTargets(int* apTargets, int alNumOfTargets)
	{ (void)apTargets; if(alNumOfTargets > 1) ReportUnsupported("multiple draw targets"); }

	//-----------------------------------------------------------------------
	// Render state
	//-----------------------------------------------------------------------

	void cLowLevelGraphicsKvGpu::SetColorWriteActive(bool abR, bool abG, bool abB, bool abA)
	{ mState.mvColorWrite[0] = abR; mState.mvColorWrite[1] = abG; mState.mvColorWrite[2] = abB; mState.mvColorWrite[3] = abA; }
	void cLowLevelGraphicsKvGpu::SetDepthWriteActive(bool abX) { mState.mbDepthWrite = abX; }
	void cLowLevelGraphicsKvGpu::SetCullActive(bool abX) { mState.mbCull = abX; }
	void cLowLevelGraphicsKvGpu::SetCullMode(eCullMode aMode) { mState.mCullMode = aMode; }
	void cLowLevelGraphicsKvGpu::SetDepthTestActive(bool abX) { mState.mbDepthTest = abX; }
	void cLowLevelGraphicsKvGpu::SetDepthTestFunc(eDepthTestFunc aFunc) { mState.mDepthFunc = aFunc; }
	// The forward programs do their own alpha test.
	void cLowLevelGraphicsKvGpu::SetAlphaTestActive(bool abX) { (void)abX; }
	void cLowLevelGraphicsKvGpu::SetAlphaTestFunc(eAlphaTestFunc aFunc, float afRef) { (void)aFunc; (void)afRef; }
	void cLowLevelGraphicsKvGpu::SetStencilActive(bool abX) { if(abX) ReportUnsupported("stencil"); }
	void cLowLevelGraphicsKvGpu::SetStencilWriteMask(unsigned int alMask) { (void)alMask; }
	void cLowLevelGraphicsKvGpu::SetStencil(eStencilFunc, int, unsigned int, eStencilOp, eStencilOp, eStencilOp) {}
	void cLowLevelGraphicsKvGpu::SetStencilTwoSide(eStencilFunc, eStencilFunc, int, unsigned int,
		eStencilOp, eStencilOp, eStencilOp, eStencilOp, eStencilOp, eStencilOp) {}
	void cLowLevelGraphicsKvGpu::SetScissorActive(bool abX) { mbScissorActive = abX; }
	void cLowLevelGraphicsKvGpu::SetScissorRect(const cVector2l& avPos, const cVector2l& avSize)
	{ mvScissorPos = avPos; mvScissorSize = avSize; }

	void cLowLevelGraphicsKvGpu::SetClipPlane(int alIdx, const cPlanef& aPlane)
	{ if(alIdx >= 0 && alIdx < kMaxClipPlanes) mvClipPlanes[alIdx] = aPlane; }
	cPlanef cLowLevelGraphicsKvGpu::GetClipPlane(int alIdx)
	{ return alIdx >= 0 && alIdx < kMaxClipPlanes ? mvClipPlanes[alIdx] : cPlanef(); }
	void cLowLevelGraphicsKvGpu::SetClipPlaneActive(int alIdx, bool abX)
	{ if(alIdx >= 0 && alIdx < kMaxClipPlanes) mvClipPlaneActive[alIdx] = abX; }

	void cLowLevelGraphicsKvGpu::SetColor(const cColor& aColor) { (void)aColor; }
	void cLowLevelGraphicsKvGpu::SetBlendActive(bool abX) { mState.mbBlend = abX; }
	void cLowLevelGraphicsKvGpu::SetBlendFunc(eBlendFunc aSrc, eBlendFunc aDst)
	{ SetBlendFuncSeparate(aSrc, aDst, aSrc, aDst); }
	void cLowLevelGraphicsKvGpu::SetBlendFuncSeparate(eBlendFunc aSrcColor, eBlendFunc aDstColor,
		eBlendFunc aSrcAlpha, eBlendFunc aDstAlpha)
	{
		mState.mBlendSrcColor = aSrcColor; mState.mBlendDstColor = aDstColor;
		mState.mBlendSrcAlpha = aSrcAlpha; mState.mBlendDstAlpha = aDstAlpha;
	}
	void cLowLevelGraphicsKvGpu::SetPolygonOffsetActive(bool abX) { mState.mbPolygonOffset = abX; }
	void cLowLevelGraphicsKvGpu::SetPolygonOffset(float afBias, float afSlopeScaleBias)
	{ mState.mfPolygonOffsetBias = afBias; mState.mfPolygonOffsetSlope = afSlopeScaleBias; }

	//-----------------------------------------------------------------------
	// Matrices and textures
	//-----------------------------------------------------------------------

	void cLowLevelGraphicsKvGpu::PushMatrix(eMatrix aMtxType)
	{ mvMatrices[aMtxType].mvStack.push_back(mvMatrices[aMtxType].mMatrix); }
	void cLowLevelGraphicsKvGpu::PopMatrix(eMatrix aMtxType)
	{
		cMatrixState& state = mvMatrices[aMtxType];
		if(state.mvStack.empty()) { ReportUnsupported("PopMatrix on an empty stack"); return; }
		state.mMatrix = state.mvStack.back();
		state.mvStack.pop_back();
	}
	void cLowLevelGraphicsKvGpu::SetIdentityMatrix(eMatrix aMtxType)
	{ mvMatrices[aMtxType].mMatrix = cMatrixf::Identity; }
	void cLowLevelGraphicsKvGpu::SetMatrix(eMatrix aMtxType, const cMatrixf& aMtx)
	{ mvMatrices[aMtxType].mMatrix = aMtx; }
	void cLowLevelGraphicsKvGpu::SetOrthoProjection(const cVector2f& avSize, float afMin, float afMax)
	{
		if(!MakeOrtho(mvMatrices[eMatrix_Projection].mMatrix, 0, avSize.x, avSize.y, 0, afMin, afMax))
			ReportUnsupported("degenerate SetOrthoProjection");
	}
	void cLowLevelGraphicsKvGpu::SetOrthoProjection(const cVector3f& avMin, const cVector3f& avMax)
	{
		if(!MakeOrtho(mvMatrices[eMatrix_Projection].mMatrix, avMin.x, avMax.x, avMax.y, avMin.y, avMin.z, avMax.z))
			ReportUnsupported("degenerate SetOrthoProjection");
	}

	void cLowLevelGraphicsKvGpu::SetTexture(unsigned int alUnit, iTexture* apTex)
	{
		if(alUnit < static_cast<unsigned int>(cKvGpuDrawCall::kMaxTextures)) mvTextures[alUnit] = apTex;
		else if(apTex) ReportUnsupported("texture unit above 7");
	}
	void cLowLevelGraphicsKvGpu::SetActiveTextureUnit(unsigned int alUnit) { (void)alUnit; }
	void cLowLevelGraphicsKvGpu::SetTextureEnv(eTextureParam aParam, int alVal) { (void)aParam; (void)alVal; }
	void cLowLevelGraphicsKvGpu::SetTextureConstantColor(const cColor& aColor) { (void)aColor; }

	//-----------------------------------------------------------------------
	// Submission
	//-----------------------------------------------------------------------

	void cLowLevelGraphicsKvGpu::FillState(cKvGpuPipelineState& aState) const
	{
		aState = mState;
		aState.mViewport = cKvGpuRect(mvFrameBufferPos.x, mvFrameBufferPos.y,
			mvFrameBufferSize.x, mvFrameBufferSize.y);
		const cVector2l target = GetTargetSize();
		aState.mScissor = Intersect(aState.mViewport, cKvGpuRect(0, 0, target.x, target.y));
		if(mbScissorActive)
			aState.mScissor = Intersect(aState.mScissor, cKvGpuRect(mvScissorPos.x, mvScissorPos.y,
				std::max(0, mvScissorSize.x), std::max(0, mvScissorSize.y)));
	}

	void cLowLevelGraphicsKvGpu::Submit(cKvGpuDrawCall& aCall, bool abGui)
	{
		cPerfScope perfScope(ePerfZone_Backend);
		if(aCall.mState.mScissor.w <= 0 || aCall.mState.mScissor.h <= 0) return;
		memcpy(aCall.mvProjection, mvMatrices[eMatrix_Projection].mMatrix.v, sizeof(aCall.mvProjection));
		memcpy(aCall.mvModelView, mvMatrices[eMatrix_ModelView].mMatrix.v, sizeof(aCall.mvModelView));

		if(!(aCall.mState == mLastState)) ++mStats.mlStateChanges;
		if(aCall.mProgram != mLastProgram) ++mStats.mlProgramChanges;
		for(int i = 0; i < cKvGpuDrawCall::kMaxTextures; ++i)
			if(aCall.mvTextures[i] != 0 && aCall.mvTextures[i] != mvLastTextures[i])
			{
				++mStats.mlTextureChanges;
				mvLastTextures[i] = aCall.mvTextures[i];
			}
		mLastState = aCall.mState;
		mLastProgram = aCall.mProgram;
		const uint32_t triangles = aCall.mlIndexCount / 3u;
		if(abGui) { ++mStats.mlGuiDraws; mStats.mlGuiTriangles += triangles; }
		else { ++mStats.mlDraws; mStats.mlTriangles += triangles; }
		if(aCall.mlMesh == 0) mStats.mlTransientVertices += aCall.mlVertexCount;
		++mStats.mvProgramDraws[aCall.mProgram];
		mpDevice->Draw(aCall);
	}

	bool cLowLevelGraphicsKvGpu::DrawForward(uint32_t alMesh, const cKvGpuVertex* apVertices,
		unsigned int alVertexCount, const uint16_t* apIndices, unsigned int alIndexCount, uint32_t alOrderedIndex)
	{
		cPerfScope perfScope(ePerfZone_Backend);
		if(mpCurrentProgram == NULL || mpCurrentProgram->GetProgram() == eKvGpuProgram_Unsupported)
		{
			ReportUnsupported("mesh draw without a hardware program");
			return false;
		}
		cKvGpuDrawCall call;
		call.mProgram = mpCurrentProgram->GetProgram();
		FillState(call.mState);
		// Triangles that are mixed with those before them stay in their order;
		// adding gives the same sum in any order.
		const bool bAnyOrder = !call.mState.mbBlend ||
			(call.mState.mBlendDstColor == eBlendFunc_One && call.mState.mBlendDstAlpha == eBlendFunc_One);
		call.mlFirstIndex = bAnyOrder ? alOrderedIndex : 0;
		call.mlMesh = alMesh;
		call.mpVertices = apVertices;
		call.mlVertexCount = alVertexCount;
		call.mpIndices = apIndices;
		call.mlIndexCount = alIndexCount;
		call.mpUniforms = &mpCurrentProgram->GetUniforms();
		for(int i = 0; i < cKvGpuDrawCall::kMaxTextures; ++i)
		{
			cTextureKvGpu* pTexture = static_cast<cTextureKvGpu*>(mvTextures[i]);
			call.mvTextures[i] = pTexture ? pTexture->GetDeviceTexture() : 0;
			if(pTexture) call.mvSamplers[i] = pTexture->GetSampler();
		}
		Submit(call, false);
		return true;
	}

	bool cLowLevelGraphicsKvGpu::DrawForwardMesh(const cKvGpuMesh& aMesh,
		unsigned int alIndexCount, eVertexBufferDrawType aDrawType)
	{
		if(aDrawType != eVertexBufferDrawType_Tri || !aMesh.IsValid() || alIndexCount > aMesh.GetIndexCount())
			return false;
		return DrawForward(aMesh.GetId(), aMesh.GetVertices(), aMesh.GetVertexCount(),
			aMesh.GetIndices(), alIndexCount, alIndexCount == aMesh.GetIndexCount() ? aMesh.mlOrderedIndex : 0);
	}

	bool cLowLevelGraphicsKvGpu::DrawForwardMeshTransient(const cKvGpuVertex* apVertices,
		unsigned int alVertexCount, const uint16_t* apIndices, unsigned int alIndexCount,
		eVertexBufferDrawType aDrawType)
	{
		if(aDrawType != eVertexBufferDrawType_Tri || alVertexCount == 0 || alIndexCount == 0) return false;
		return DrawForward(0, apVertices, alVertexCount, apIndices, alIndexCount, 0);
	}

	// The interface clips with four axis-aligned planes given in eye space, in
	// the order bottom, top, left, right. They become a pixel rectangle.
	bool cLowLevelGraphicsKvGpu::GetGuiClipRect(cKvGpuRect& aRect)
	{
		int active = 0;
		for(int i = 0; i < 4; ++i) active += mvClipPlaneActive[i] ? 1 : 0;
		if(active == 0) return true;
		const cPlanef* p = mvClipPlanes;
		if(active != 4 || p[0].b == 0 || p[1].b == 0 || p[2].a == 0 || p[3].a == 0)
		{
			ReportUnsupported("interface clip planes that are not a rectangle");
			return false;
		}
		const cMatrixf& projection = mvMatrices[eMatrix_Projection].mMatrix;
		const cVector3f a = TransformPoint(projection, cVector3f(-p[2].d / p[2].a, -p[1].d / p[1].b, 0));
		const cVector3f b = TransformPoint(projection, cVector3f(-p[3].d / p[3].a, -p[0].d / p[0].b, 0));
		const float w = static_cast<float>(mvFrameBufferSize.x), h = static_cast<float>(mvFrameBufferSize.y);
		const float x0 = (std::min(a.x, b.x) + 1) * 0.5f * w, x1 = (std::max(a.x, b.x) + 1) * 0.5f * w;
		const float y0 = (1 - std::max(a.y, b.y)) * 0.5f * h, y1 = (1 - std::min(a.y, b.y)) * 0.5f * h;
		// A pixel belongs to the rectangle when its center does.
		const int px0 = static_cast<int>(std::ceil(x0 - 0.5f)), px1 = static_cast<int>(std::ceil(x1 - 0.5f));
		const int py0 = static_cast<int>(std::ceil(y0 - 0.5f)), py1 = static_cast<int>(std::ceil(y1 - 0.5f));
		aRect = Intersect(aRect, cKvGpuRect(mvFrameBufferPos.x + px0, mvFrameBufferPos.y + py0,
			std::max(0, px1 - px0), std::max(0, py1 - py0)));
		return true;
	}

	void cLowLevelGraphicsKvGpu::SubmitGui(const cKvGpuVertex* apVertices, unsigned int alVertexCount,
		const uint16_t* apIndices, unsigned int alIndexCount)
	{
		if(alVertexCount == 0 || alIndexCount == 0) return;
		cTextureKvGpu* pTexture = static_cast<cTextureKvGpu*>(mvTextures[0]);
		cKvGpuDrawCall call;
		call.mProgram = pTexture ? eKvGpuProgram_GuiTexture : eKvGpuProgram_GuiColor;
		FillState(call.mState);
		if(!GetGuiClipRect(call.mState.mScissor)) return;
		// Interface draws never use the depth buffer of the display.
		if(mpCurrentFrameBuffer == NULL) call.mState.mbDepthTest = false;
		call.mlFirstIndex = 0;
		call.mlMesh = 0;
		call.mpVertices = apVertices;
		call.mlVertexCount = alVertexCount;
		call.mpIndices = apIndices;
		call.mlIndexCount = alIndexCount;
		call.mpUniforms = NULL;
		for(int i = 0; i < cKvGpuDrawCall::kMaxTextures; ++i) call.mvTextures[i] = 0;
		if(pTexture)
		{
			call.mvTextures[0] = pTexture->GetDeviceTexture();
			call.mvSamplers[0] = pTexture->GetSampler();
			if(pTexture->GetType() == eTextureType_Rect && pTexture->GetWidth() > 0 && pTexture->GetHeight() > 0)
			{
				// Rectangle textures use texel coordinates.
				if(apVertices != (mvScratchVertices.empty() ? NULL : &mvScratchVertices[0]))
					mvScratchVertices.assign(apVertices, apVertices + alVertexCount);
				for(size_t i = 0; i < mvScratchVertices.size(); ++i)
				{
					mvScratchVertices[i].texCoord[0] /= static_cast<float>(pTexture->GetWidth());
					mvScratchVertices[i].texCoord[1] /= static_cast<float>(pTexture->GetHeight());
				}
				call.mpVertices = &mvScratchVertices[0];
			}
		}
		Submit(call, true);
	}

	void cLowLevelGraphicsKvGpu::AddGuiVertex(float afX, float afY, float afZ, float afU, float afV,
		const cColor& aColor)
	{
		(void)afZ;
		cKvGpuVertex v;
		memset(&v, 0, sizeof(v));
		v.position[0] = afX; v.position[1] = afY; v.position[2] = 0; v.position[3] = 1;
		v.normal[2] = 1;
		v.color[0] = aColor.r; v.color[1] = aColor.g; v.color[2] = aColor.b; v.color[3] = aColor.a;
		v.texCoord[0] = afU; v.texCoord[1] = afV;
		mvBatchVertices.push_back(v);
	}

	void cLowLevelGraphicsKvGpu::DrawGuiQuad(const cKvGpuVertex* apCorners)
	{
		static const uint16_t indices[6] = { 0, 1, 2, 0, 2, 3 };
		SubmitGui(apCorners, 4, indices, 6);
	}

	void cLowLevelGraphicsKvGpu::DrawTriangle(tVertexVec& avVtx) { (void)avVtx; ReportUnsupported("DrawTriangle"); }

	void cLowLevelGraphicsKvGpu::DrawQuad(const cVector3f& avPos, const cVector2f& avSize, const cColor& aColor)
	{ DrawQuad(avPos, avSize, cVector2f(0, 0), cVector2f(1, 1), aColor); }

	void cLowLevelGraphicsKvGpu::DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
		const cVector2f& avMinTexCoord, const cVector2f& avMaxTexCoord, const cColor& aColor)
	{
		std::vector<cKvGpuVertex> saved;
		saved.swap(mvBatchVertices);
		AddGuiVertex(avPos.x, avPos.y, avPos.z, avMinTexCoord.x, avMinTexCoord.y, aColor);
		AddGuiVertex(avPos.x + avSize.x, avPos.y, avPos.z, avMaxTexCoord.x, avMinTexCoord.y, aColor);
		AddGuiVertex(avPos.x + avSize.x, avPos.y + avSize.y, avPos.z, avMaxTexCoord.x, avMaxTexCoord.y, aColor);
		AddGuiVertex(avPos.x, avPos.y + avSize.y, avPos.z, avMinTexCoord.x, avMaxTexCoord.y, aColor);
		DrawGuiQuad(&mvBatchVertices[0]);
		mvBatchVertices.swap(saved);
	}

	void cLowLevelGraphicsKvGpu::DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
		const cVector2f& avMinTexCoord0, const cVector2f& avMaxTexCoord0, const cVector2f&,
		const cVector2f&, const cColor& aColor)
	{ DrawQuad(avPos, avSize, avMinTexCoord0, avMaxTexCoord0, aColor); }

	void cLowLevelGraphicsKvGpu::DrawQuad(const tVertexVec& avVtx)
	{
		if(avVtx.size() < 4) return;
		std::vector<cKvGpuVertex> saved;
		saved.swap(mvBatchVertices);
		for(int i = 0; i < 4; ++i)
			AddGuiVertex(avVtx[i].pos.x, avVtx[i].pos.y, avVtx[i].pos.z, avVtx[i].tex.x, avVtx[i].tex.y, avVtx[i].col);
		DrawGuiQuad(&mvBatchVertices[0]);
		mvBatchVertices.swap(saved);
	}
	void cLowLevelGraphicsKvGpu::DrawQuad(const tVertexVec& avVtx, const cColor aCol)
	{
		tVertexVec vertices(avVtx);
		for(size_t i = 0; i < vertices.size(); ++i) vertices[i].col = aCol;
		DrawQuad(vertices);
	}
	void cLowLevelGraphicsKvGpu::DrawQuad(const tVertexVec& avVtx, float) { DrawQuad(avVtx); }
	void cLowLevelGraphicsKvGpu::DrawQuad(const tVertexVec& avVtx, float, const cColor& aCol) { DrawQuad(avVtx, aCol); }
	void cLowLevelGraphicsKvGpu::DrawQuadMultiTex(const tVertexVec&, const tVector3fVec&) { ReportUnsupported("DrawQuadMultiTex"); }

	void cLowLevelGraphicsKvGpu::DrawLine(const cVector3f&, const cVector3f&, cColor) { ReportUnsupported("debug lines"); }
	void cLowLevelGraphicsKvGpu::DrawLine(const cVector3f&, const cColor&, const cVector3f&, const cColor&) { ReportUnsupported("debug lines"); }
	void cLowLevelGraphicsKvGpu::DrawBoxMinMax(const cVector3f&, const cVector3f&, cColor) { ReportUnsupported("debug lines"); }
	void cLowLevelGraphicsKvGpu::DrawSphere(const cVector3f&, float, cColor) { ReportUnsupported("debug lines"); }
	void cLowLevelGraphicsKvGpu::DrawSphere(const cVector3f&, float, cColor, cColor, cColor) { ReportUnsupported("debug lines"); }
	void cLowLevelGraphicsKvGpu::DrawLineQuad(const cRect2f&, float, cColor) { ReportUnsupported("debug lines"); }
	void cLowLevelGraphicsKvGpu::DrawLineQuad(const cVector3f&, const cVector2f&, cColor) { ReportUnsupported("debug lines"); }

	//-----------------------------------------------------------------------
	// Batches
	//-----------------------------------------------------------------------

	void cLowLevelGraphicsKvGpu::AddVertexToBatch(const cVertex* v)
	{ AddGuiVertex(v->pos.x, v->pos.y, v->pos.z, v->tex.x, v->tex.y, v->col); }
	void cLowLevelGraphicsKvGpu::AddVertexToBatch(const cVertex* v, const cVector3f* avTransform)
	{ AddGuiVertex(v->pos.x + avTransform->x, v->pos.y + avTransform->y, v->pos.z + avTransform->z, v->tex.x, v->tex.y, v->col); }
	void cLowLevelGraphicsKvGpu::AddVertexToBatch(const cVertex* v, const cMatrixf* aMtx)
	{
		const cVector3f p = TransformPoint(*aMtx, v->pos);
		AddGuiVertex(p.x, p.y, p.z, v->tex.x, v->tex.y, v->col);
	}
	void cLowLevelGraphicsKvGpu::AddVertexToBatch_Size2D(const cVertex* v, const cVector3f* avTransform,
		const cColor* apCol, const float& afW, const float& afH)
	{ AddGuiVertex(avTransform->x + afW, avTransform->y + afH, avTransform->z, v->tex.x, v->tex.y, *apCol); }
	void cLowLevelGraphicsKvGpu::AddVertexToBatch_Raw(const cVector3f& avPos, const cColor& aColor, const cVector3f& avTex)
	{ AddGuiVertex(avPos.x, avPos.y, avPos.z, avTex.x, avTex.y, aColor); }
	void cLowLevelGraphicsKvGpu::AddIndexToBatch(int alIndex)
	{ if(alIndex >= 0) mvBatchIndices.push_back(static_cast<unsigned int>(alIndex)); }
	void cLowLevelGraphicsKvGpu::AddTexCoordToBatch(unsigned int alUnit, const cVector3f* apCoord)
	{ (void)alUnit; (void)apCoord; ReportUnsupported("AddTexCoordToBatch"); }
	void cLowLevelGraphicsKvGpu::SetBatchTextureUnitActive(unsigned int alUnit, bool abActive)
	{ if(alUnit > 0 && abActive) ReportUnsupported("batches with several textures"); }

	void cLowLevelGraphicsKvGpu::DrawGuiVertices(unsigned int alIndicesPerPrimitive)
	{
		if(mvBatchIndices.size() % alIndicesPerPrimitive != 0)
		{
			ReportUnsupported("batch with an incomplete primitive");
			return;
		}
		// 16-bit indices: cut the batch before it references too many vertices.
		size_t start = 0;
		while(start < mvBatchIndices.size())
		{
			mvScratchVertices.clear();
			mvScratchIndices.clear();
			size_t i = start;
			for(; i < mvBatchIndices.size() && mvScratchVertices.size() + alIndicesPerPrimitive <= 65535; i += alIndicesPerPrimitive)
			{
				const uint16_t base = static_cast<uint16_t>(mvScratchVertices.size());
				bool valid = true;
				for(unsigned int k = 0; k < alIndicesPerPrimitive; ++k)
					valid = valid && mvBatchIndices[i + k] < mvBatchVertices.size();
				if(!valid) { ReportUnsupported("batch index out of range"); continue; }
				for(unsigned int k = 0; k < alIndicesPerPrimitive; ++k)
					mvScratchVertices.push_back(mvBatchVertices[mvBatchIndices[i + k]]);
				for(unsigned int k = 2; k < alIndicesPerPrimitive; ++k)
				{
					mvScratchIndices.push_back(base);
					mvScratchIndices.push_back(static_cast<uint16_t>(base + k - 1));
					mvScratchIndices.push_back(static_cast<uint16_t>(base + k));
				}
			}
			start = i;
			if(!mvScratchIndices.empty())
				SubmitGui(&mvScratchVertices[0], static_cast<unsigned int>(mvScratchVertices.size()),
					&mvScratchIndices[0], static_cast<unsigned int>(mvScratchIndices.size()));
		}
	}

	void cLowLevelGraphicsKvGpu::FlushTriBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear)
	{
		(void)aTypeFlags;
		DrawGuiVertices(3);
		if(abAutoClear) ClearBatch();
	}
	void cLowLevelGraphicsKvGpu::FlushQuadBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear)
	{
		(void)aTypeFlags;
		DrawGuiVertices(4);
		if(abAutoClear) ClearBatch();
	}
	void cLowLevelGraphicsKvGpu::ClearBatch() { mvBatchVertices.clear(); mvBatchIndices.clear(); }
}
