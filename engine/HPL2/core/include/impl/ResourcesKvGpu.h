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

#ifndef HPL_RESOURCES_KVGPU_H
#define HPL_RESOURCES_KVGPU_H

#include "graphics/FrameBuffer.h"
#include "graphics/GPUProgram.h"
#include "graphics/GPUShader.h"
#include "graphics/OcclusionQuery.h"
#include "graphics/Texture.h"
#include "impl/KvGpuDevice.h"

#include <string>
#include <vector>

namespace hpl {

	class cLowLevelGraphicsKvGpu;

	class cTextureKvGpu : public iTexture
	{
	public:
		cTextureKvGpu(const tString& asName, const tWString& asFullPath,
			eTextureType aType, eTextureUsage aUsage,
			cLowLevelGraphicsKvGpu* apGraphics);
		~cTextureKvGpu() override;

		bool CreateFromBitmap(cBitmap* apBitmap) override;
		bool CreateAnimFromBitmapVec(std::vector<cBitmap*>* apBitmaps) override;
		bool CreateCubeFromBitmapVec(std::vector<cBitmap*>* apBitmaps) override;
		bool CreateFromRawData(const cVector3l& avSize, ePixelFormat aFormat,
			unsigned char* apData) override;
		void SetRawData(int alLevel, const cVector3l& avOffset,
			const cVector3l& avSize, ePixelFormat aFormat, void* apData) override;

		void SetFilter(eTextureFilter aFilter) override { mFilter = aFilter; }
		void SetAnisotropyDegree(float afX) override { mfAnisotropyDegree = afX; }
		void SetWrapS(eTextureWrap aMode) override { mWrapS = aMode; }
		void SetWrapT(eTextureWrap aMode) override { mWrapT = aMode; }
		void SetWrapR(eTextureWrap aMode) override { mWrapR = aMode; }
		void SetWrapSTR(eTextureWrap aMode) override
		{ mWrapS = aMode; mWrapT = aMode; mWrapR = aMode; }
		void SetCompareMode(eTextureCompareMode aMode) override { mCompareMode = aMode; }
		void SetCompareFunc(eTextureCompareFunc aFunc) override { mCompareFunc = aFunc; }
		void AutoGenerateMipmaps() override {}

		void Update(float afTimeStep) override;
		bool HasAnimation() override { return mvFrames.size() > 1; }
		void NextFrame() override;
		void PrevFrame() override;
		float GetT() override;
		float GetTimeCount() override { return mfTimeCount; }
		void SetTimeCount(float afX) override { mfTimeCount = afX; }
		int GetCurrentLowlevelHandle() override
		{ return static_cast<int>(GetDeviceTexture()); }

		uint32_t GetDeviceTexture() const
		{ return mvFrames.empty() ? 0 : mvFrames[mlFrame]; }
		cKvGpuSampler GetSampler() const;

	private:
		uint32_t CreateDeviceTexture(cBitmap* const* apBitmaps,
			const int* apImages, int alFaces);
		void DestroyFrames();

		cLowLevelGraphicsKvGpu* mpGraphics;
		std::vector<uint32_t> mvFrames;
		size_t mlFrame;
		uint32_t mlLevels;
		float mfTimeCount;
		float mfTimeDirection;
	};

	class cDepthStencilBufferKvGpu : public iDepthStencilBuffer
	{
	public:
		cDepthStencilBufferKvGpu(const cVector2l& avSize, int alDepthBits,
			int alStencilBits)
			: iDepthStencilBuffer(avSize, alDepthBits, alStencilBits) {}
	};

	class cFrameBufferKvGpu : public iFrameBuffer
	{
	public:
		cFrameBufferKvGpu(const tString& asName, iLowLevelGraphics* apGraphics)
			: iFrameBuffer(asName, apGraphics) {}
		void SetTexture2D(int alColorIdx, iTexture* apTexture, int alMip = 0) override;
		void SetTexture3D(int, iTexture*, int, int = 0) override;
		void SetTextureCubeMap(int, iTexture*, int, int = 0) override;
		void SetDepthTexture2D(iTexture*, int = 0) override;
		void SetDepthTextureCubeMap(iTexture*, int, int = 0) override;
		void SetDepthStencilBuffer(iDepthStencilBuffer* apBuffer) override;
		bool CompileAndValidate() override;
		void PostBindUpdate() override {}
		uint32_t GetDeviceTexture() const;
	};

	class cGpuShaderKvGpu : public iGpuShader
	{
	public:
		cGpuShaderKvGpu(const tString& asName, eGpuShaderType aType)
			: iGpuShader(asName, _W(""), aType, eGpuProgramFormat_CG) {}
		bool SamplerNeedsTextureUnitSetup() override { return true; }
		// The hardware has fixed modes: the program name selects one, the
		// shader text is never compiled.
		bool CreateFromFile(const tWString&, const tString&, bool) override
		{ return true; }
		bool CreateFromString(const char*, const tString&, bool) override
		{ return true; }
		bool Reload() override { return false; }
		void Unload() override {}
		void Destroy() override {}
	};

	class cGpuProgramKvGpu : public iGpuProgram
	{
	public:
		cGpuProgramKvGpu(const tString& asName, cLowLevelGraphicsKvGpu* apGraphics);
		~cGpuProgramKvGpu() override;
		bool Link() override;
		void Bind() override;
		void UnBind() override;
		bool CanAccessAPIMatrix() override { return false; }
		bool SetSamplerToUnit(const tString&, int) override { return true; }
		int GetVariableId(const tString& asName) override;
		bool GetVariableAsId(const tString& asName, int alId) override;
		bool SetInt(int alVarId, int alX) override;
		bool SetFloat(int alVarId, float afX) override;
		bool SetVec2f(int alVarId, float afX, float afY) override;
		bool SetVec3f(int alVarId, float afX, float afY, float afZ) override;
		bool SetVec4f(int alVarId, float afX, float afY, float afZ,
			float afW) override;
		bool SetMatrixf(int alVarId, const cMatrixf& aMtx) override;
		bool SetMatrixf(int alVarId, eGpuShaderMatrix, eGpuShaderMatrixOp) override;

		eKvGpuProgram GetProgram() const { return mProgram; }
		const tKvGpuUniformVec& GetUniforms() const { return mvUniforms; }

	private:
		bool Set(int alVarId, const float* apValues, uint32_t alCount);
		cLowLevelGraphicsKvGpu* mpGraphics;
		eKvGpuProgram mProgram;
		tKvGpuUniformVec mvUniforms;
		std::vector<int> mvIdToUniform;
	};

	// The forward renderer never waits for query results: everything is visible.
	class cOcclusionQueryKvGpu : public iOcclusionQuery
	{
	public:
		void Begin() override {}
		void End() override {}
		bool FetchResults() override { return true; }
		unsigned int GetSampleCount() override { return 1; }
	};

	// Mesh ownership used by cVertexBufferKvGpu.
	class cKvGpuMesh
	{
	public:
		cKvGpuMesh() : mlId(0), mlOrderedIndex(0) {}
		bool IsValid() const { return mlId != 0; }
		bool NeedsRetirement() const { return mlId != 0; }
		uint32_t GetId() const { return mlId; }
		const cKvGpuVertex* GetVertices() const { return &mvVertices[0]; }
		const uint16_t* GetIndices() const { return &mvIndices[0]; }
		unsigned int GetVertexCount() const
		{ return static_cast<unsigned int>(mvVertices.size()); }
		unsigned int GetIndexCount() const
		{ return static_cast<unsigned int>(mvIndices.size()); }
	private:
		friend class cLowLevelGraphicsKvGpu;
		uint32_t mlId;
		uint32_t mlOrderedIndex;	// where the device keeps the faster order, 0: nowhere
		std::vector<cKvGpuVertex> mvVertices;
		std::vector<uint16_t> mvIndices;
	};
}
#endif // HPL_RESOURCES_KVGPU_H
