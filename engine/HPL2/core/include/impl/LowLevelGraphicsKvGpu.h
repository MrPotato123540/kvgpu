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

#ifndef HPL_LOW_LEVEL_GRAPHICS_KVGPU_H
#define HPL_LOW_LEVEL_GRAPHICS_KVGPU_H

#include "graphics/LowLevelGraphics.h"
#include "impl/KvGpuDevice.h"
#include "impl/ResourcesKvGpu.h"

#include <chrono>
#include <stdio.h>
#include <vector>

struct SDL_Window;

namespace hpl {

	/**
	 * Graphics backend for the forward renderer that talks to an iKvGpuDevice.
	 * It keeps the engine's render state, turns interface quads and forward
	 * meshes into indexed triangle draws and counts everything it submits.
	 */
	class cLowLevelGraphicsKvGpu : public iLowLevelGraphics
	{
	public:
		// Takes ownership of the device.
		explicit cLowLevelGraphicsKvGpu(iKvGpuDevice* apDevice);
		~cLowLevelGraphicsKvGpu() override;

		bool Init(int alWidth, int alHeight, int alDisplay, int alBpp,
			int abFullscreen, int alMultisampling,
			eGpuProgramFormat aGpuProgramFormat,
			const tString& asWindowCaption,
			const cVector2l& avWindowPos) override;
		eGpuProgramFormat GetGpuProgramFormat() override;
		int GetCaps(eGraphicCaps aType) override;
		void ShowCursor(bool abX) override;
		void SetWindowGrab(bool abX) override;
		void SetRelativeMouse(bool abX) override;
		void SetWindowCaption(const tString& asName) override;
		bool GetWindowMouseFocus() override;
		bool GetWindowInputFocus() override;
		bool GetWindowIsVisible() override;
		int GetMultisampling() override;
		cVector2f GetScreenSizeFloat() override;
		const cVector2l& GetScreenSizeInt() override;
		bool SetDisplayMode(const cVideoMode& aVideoMode,
			bool abFullscreen) override;
		bool GetFullscreenModeActive() override;
		void SetVsyncActive(bool abX, bool abAdaptive = false) override;
		void SetMultisamplingActive(bool abX) override;
		void SetGammaCorrection(float afX) override;
		float GetGammaCorrection() override;

		iFontData* CreateFontData(const tString& asName) override;
		iGpuProgram* CreateGpuProgram(const tString& asName) override;
		iGpuShader* CreateGpuShader(const tString& asName,
			eGpuShaderType aType) override;
		/* Release process-global vitaShaRK state after startup catalog creation. */
		/* Developer compiler harnesses disable cache before creating shaders. */
		iTexture* CreateTexture(const tString& asName, eTextureType aType,
			eTextureUsage aUsage) override;
		iVertexBuffer* CreateVertexBuffer(eVertexBufferType aType,
			eVertexBufferDrawType aDrawType,
			eVertexBufferUsageType aUsageType,
			int alReserveVtxSize = 0, int alReserveIdxSize = 0) override;
		iFrameBuffer* CreateFrameBuffer(const tString& asName) override;
		iDepthStencilBuffer* CreateDepthStencilBuffer(
			const cVector2l& avSize, int alDepthBits,
			int alStencilBits) override;
		iOcclusionQuery* CreateOcclusionQuery() override;

		void ClearFrameBuffer(tClearFrameBufferFlag aFlags) override;
		void SetClearColor(const cColor& aCol) override;
		void SetClearDepth(float afDepth) override;
		void SetClearStencil(int alVal) override;
		void FlushRendering() override;
		void WaitAndFinishRendering() override;
		void SwapBuffers() override;
		bool BeginResourceRetirementBatch() override;
		void EndResourceRetirementBatch() override;
		void CopyFrameBufferToTexure(iTexture* apTex,
			const cVector2l& avPos, const cVector2l& avSize,
			const cVector2l& avTexOffset = 0) override;
		bool CopyPresentedFrameBufferToTexture(iTexture* apTex,
			const cVector2l& avPos, const cVector2l& avSize,
			const cVector2l& avTexOffset = 0) override;
		cBitmap* CopyFrameBufferToBitmap(
			const cVector2l& avScreenPos = 0,
			const cVector2l& avScreenSize = -1) override;
		void SetCurrentFrameBuffer(iFrameBuffer* apFrameBuffer,
			const cVector2l& avPos = 0,
			const cVector2l& avSize = -1) override;
		iFrameBuffer* GetCurrentFrameBuffer() override;
		void SetFrameBufferDrawTargets(int* apTargets,
			int alNumOfTargets) override;

		void SetColorWriteActive(bool abR, bool abG, bool abB,
			bool abA) override;
		void SetDepthWriteActive(bool abX) override;
		void SetCullActive(bool abX) override;
		void SetCullMode(eCullMode aMode) override;
		void SetDepthTestActive(bool abX) override;
		void SetDepthTestFunc(eDepthTestFunc aFunc) override;
		void SetAlphaTestActive(bool abX) override;
		void SetAlphaTestFunc(eAlphaTestFunc aFunc, float afRef) override;
		void SetStencilActive(bool abX) override;
		void SetStencilWriteMask(unsigned int alMask) override;
		void SetStencil(eStencilFunc aFunc, int alRef, unsigned int aMask,
			eStencilOp aFailOp, eStencilOp aZFailOp,
			eStencilOp aZPassOp) override;
		void SetStencilTwoSide(eStencilFunc aFrontFunc,
			eStencilFunc aBackFunc, int alRef, unsigned int aMask,
			eStencilOp aFrontFailOp, eStencilOp aFrontZFailOp,
			eStencilOp aFrontZPassOp, eStencilOp aBackFailOp,
			eStencilOp aBackZFailOp, eStencilOp aBackZPassOp) override;
		void SetScissorActive(bool abX) override;
		void SetScissorRect(const cVector2l& avPos,
			const cVector2l& avSize) override;
		void SetClipPlane(int alIdx, const cPlanef& aPlane) override;
		cPlanef GetClipPlane(int alIdx) override;
		void SetClipPlaneActive(int alIdx, bool abX) override;
		void SetColor(const cColor& aColor) override;
		void SetBlendActive(bool abX) override;
		void SetBlendFunc(eBlendFunc aSrcFactor,
			eBlendFunc aDestFactor) override;
		void SetBlendFuncSeparate(eBlendFunc aSrcFactorColor,
			eBlendFunc aDestFactorColor, eBlendFunc aSrcFactorAlpha,
			eBlendFunc aDestFactorAlpha) override;
		void SetPolygonOffsetActive(bool abX) override;
		void SetPolygonOffset(float afBias,
			float afSlopeScaleBias) override;

		void PushMatrix(eMatrix aMtxType) override;
		void PopMatrix(eMatrix aMtxType) override;
		void SetIdentityMatrix(eMatrix aMtxType) override;
		void SetMatrix(eMatrix aMtxType, const cMatrixf& aMtx) override;
		void SetOrthoProjection(const cVector2f& avSize, float afMin,
			float afMax) override;
		void SetOrthoProjection(const cVector3f& avMin,
			const cVector3f& avMax) override;

		void SetTexture(unsigned int alUnit, iTexture* apTex) override;
		void SetActiveTextureUnit(unsigned int alUnit) override;
		void SetTextureEnv(eTextureParam aParam, int alVal) override;
		void SetTextureConstantColor(const cColor& aColor) override;

		void DrawTriangle(tVertexVec& avVtx) override;
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
			const cColor& aColor = cColor(1, 1)) override;
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
			const cVector2f& avMinTexCoord,
			const cVector2f& avMaxTexCoord,
			const cColor& aColor = cColor(1, 1)) override;
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
			const cVector2f& avMinTexCoord0,
			const cVector2f& avMaxTexCoord0,
			const cVector2f& avMinTexCoord1,
			const cVector2f& avMaxTexCoord1,
			const cColor& aColor = cColor(1, 1)) override;
		void DrawQuad(const tVertexVec& avVtx) override;
		void DrawQuad(const tVertexVec& avVtx, const cColor aCol) override;
		void DrawQuad(const tVertexVec& avVtx, float afZ) override;
		void DrawQuad(const tVertexVec& avVtx, float afZ,
			const cColor& aCol) override;
		void DrawQuadMultiTex(const tVertexVec& avVtx,
			const tVector3fVec& avExtraUvs) override;
		void DrawLine(const cVector3f& avBegin, const cVector3f& avEnd,
			cColor aCol) override;
		void DrawLine(const cVector3f& avBegin, const cColor& aBeginCol,
			const cVector3f& avEnd, const cColor& aEndCol) override;
		void DrawBoxMinMax(const cVector3f& avMin, const cVector3f& avMax,
			cColor aCol) override;
		void DrawSphere(const cVector3f& avPos, float afRadius,
			cColor aCol) override;
		void DrawSphere(const cVector3f& avPos, float afRadius,
			cColor aColX, cColor aColY, cColor aColZ) override;
		void DrawLineQuad(const cRect2f& aRect, float afZ,
			cColor aCol) override;
		void DrawLineQuad(const cVector3f& avPos, const cVector2f& avSize,
			cColor aCol) override;

		void AddVertexToBatch(const cVertex* apVtx) override;
		void AddVertexToBatch(const cVertex* apVtx,
			const cVector3f* avTransform) override;
		void AddVertexToBatch(const cVertex* apVtx,
			const cMatrixf* aMtx) override;
		void AddVertexToBatch_Size2D(const cVertex* apVtx,
			const cVector3f* avTransform, const cColor* apCol,
			const float& afW, const float& afH) override;
		void AddVertexToBatch_Raw(const cVector3f& avPos,
			const cColor& aColor, const cVector3f& avTex) override;
		void AddIndexToBatch(int alIndex) override;
		void AddTexCoordToBatch(unsigned int alUnit,
			const cVector3f* apCoord) override;
		void SetBatchTextureUnitActive(unsigned int alUnit,
			bool abActive) override;
		void FlushTriBatch(tVtxBatchFlag aTypeFlags,
			bool abAutoClear = true) override;
		void FlushQuadBatch(tVtxBatchFlag aTypeFlags,
			bool abAutoClear = true) override;
		void ClearBatch() override;

		/** Submit one compiled engine mesh through the currently bound native
		 * forward program. Vertex buffers call this method from Draw(); keeping
		 * pipeline state here preserves iLowLevelGraphics as its sole owner. */
		
		// Used by the resource classes.
		uint32_t CreateDeviceTexture(const cKvGpuTextureDesc& aDesc,
			const cKvGpuTextureLevel* apLevels, uint64_t alBytes);
		void UpdateDeviceTexture(uint32_t alTexture, uint32_t alLevel,
			const cKvGpuRect& aRect, const void* apRgba);
		void DestroyDeviceTexture(uint32_t alTexture);
		void SetCurrentProgram(cGpuProgramKvGpu* apProgram)
		{ mpCurrentProgram = apProgram; }
		void OnProgramDestroyed(cGpuProgramKvGpu* apProgram)
		{ if(mpCurrentProgram == apProgram) mpCurrentProgram = NULL; }
		void ReportUnsupported(const char* apOperation);

		// Used by cVertexBufferKvGpu.
		bool IsInitialized() const { return mbInitialized; }
		bool IsFrameActive() const { return false; }
		const char* GetLastError() const { return "device refused the mesh"; }
		int GetLastErrorCode() const { return -1; }
		bool CreateForwardMesh(cKvGpuMesh& aMesh, const cKvGpuVertex* apVertices,
			unsigned int alVertexCount, const uint16_t* apIndices,
			unsigned int alIndexCount);
		bool RetireForwardMesh(cKvGpuMesh& aMesh);
		bool DrawForwardMesh(const cKvGpuMesh& aMesh, unsigned int alIndexCount,
			eVertexBufferDrawType aDrawType);
		bool DrawForwardMeshTransient(const cKvGpuVertex* apVertices,
			unsigned int alVertexCount, const uint16_t* apIndices,
			unsigned int alIndexCount, eVertexBufferDrawType aDrawType);

		// Statistics of the last presented frame.
		const cKvGpuFrameStats& GetLastFrameStats() const { return mLastStats; }
		// The pipelines are fixed, so there is no shader catalog to close.
		void FinalizeShaderCatalogStartup() {}
		uint64_t GetPresentedFrameCount() const { return mlFrame; }
		iKvGpuDevice* GetDevice() { return mpDevice; }

	private:
		struct cMatrixState { cMatrixf mMatrix; std::vector<cMatrixf> mvStack; };

		bool DrawForward(uint32_t alMesh, const cKvGpuVertex* apVertices,
			unsigned int alVertexCount, const uint16_t* apIndices,
			unsigned int alIndexCount, uint32_t alOrderedIndex);
		void DrawGuiVertices(unsigned int alIndicesPerPrimitive);
		void AddGuiVertex(float afX, float afY, float afZ, float afU, float afV,
			const cColor& aColor);
		void DrawGuiQuad(const cKvGpuVertex* apCorners);
		void SubmitGui(const cKvGpuVertex* apVertices, unsigned int alVertexCount,
			const uint16_t* apIndices, unsigned int alIndexCount);
		void Submit(cKvGpuDrawCall& aCall, bool abGui);
		void FillState(cKvGpuPipelineState& aState) const;
		bool GetGuiClipRect(cKvGpuRect& aRect);
		cVector2l GetTargetSize() const;
		void MeasureTimes();
		void WriteStats();
		void DumpFrame();
		void ShowInWindow();

		iKvGpuDevice* mpDevice;
		SDL_Window* mpWindow;
		bool mbHasDesktop;
		std::vector<unsigned char> mvWindowPixels;
		bool mbInitialized;
		bool mbFullscreen;
		float mfGammaCorrection;
		cVector2l mvScreenSize;
		cVector2f mvScreenSizeFloat;

		float mvClearColor[4];
		float mfClearDepth;
		iFrameBuffer* mpCurrentFrameBuffer;
		cVector2l mvFrameBufferPos;
		cVector2l mvFrameBufferSize;

		cKvGpuPipelineState mState;
		bool mbScissorActive;
		cVector2l mvScissorPos, mvScissorSize;
		cPlanef mvClipPlanes[kMaxClipPlanes];
		bool mvClipPlaneActive[kMaxClipPlanes];
		cMatrixState mvMatrices[eMatrix_LastEnum];
		iTexture* mvTextures[cKvGpuDrawCall::kMaxTextures];
		cGpuProgramKvGpu* mpCurrentProgram;

		std::vector<cKvGpuVertex> mvBatchVertices;
		std::vector<unsigned int> mvBatchIndices;
		std::vector<cKvGpuVertex> mvScratchVertices;
		std::vector<uint16_t> mvScratchIndices;

		cKvGpuFrameStats mStats, mLastStats;
		cKvGpuTimes mLastTimes = {};
		std::chrono::steady_clock::time_point mLastPresent = std::chrono::steady_clock::now();
		cKvGpuPipelineState mLastState;
		eKvGpuProgram mLastProgram;
		uint32_t mvLastTextures[cKvGpuDrawCall::kMaxTextures];
		uint64_t mlFrame;
		FILE* mpStatsFile;
		std::vector<const char*> mvReported;
	};
}
#endif // HPL_LOW_LEVEL_GRAPHICS_KVGPU_H
