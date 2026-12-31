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

#ifndef HPL_KVGPU_DEVICE_H
#define HPL_KVGPU_DEVICE_H

#include "graphics/GraphicsTypes.h"
#include "impl/VitaGxmForwardMeshPolicy.h"

#include <stdint.h>
#include <stdio.h>
#include <string>
#include <vector>

namespace hpl {

	// The packed 72-byte vertex shared by the forward renderer and the GPU:
	// position4, normal3, color4, texcoord3, tangent4.
	typedef cVitaGxmForwardVertex cKvGpuVertex;

	// Scene programs of the forward renderer plus the two interface programs.
	enum eKvGpuProgram
	{
		eKvGpuProgram_Unsupported,
		eKvGpuProgram_Solid,
		eKvGpuProgram_LitDecal,
		eKvGpuProgram_Translucent,
		eKvGpuProgram_SkyBox,
		eKvGpuProgram_SceneComposite,
		eKvGpuProgram_SceneEffectsComposite,
		eKvGpuProgram_ImageTrailAccum,
		eKvGpuProgram_GuiColor,
		eKvGpuProgram_GuiTexture,
		eKvGpuProgram_Count
	};

	enum eKvGpuTextureFormat
	{
		eKvGpuTextureFormat_RGBA8,
		eKvGpuTextureFormat_BC1,
		eKvGpuTextureFormat_BC2,
		eKvGpuTextureFormat_BC3
	};

	struct cKvGpuTextureLevel
	{
		const void* mpData;	// NULL: undefined content
		uint32_t mlBytes;
	};

	struct cKvGpuTextureDesc
	{
		cKvGpuTextureDesc() : mFormat(eKvGpuTextureFormat_RGBA8), mlWidth(0),
			mlHeight(0), mlLevels(1), mbCube(false), mbRenderTarget(false) {}
		eKvGpuTextureFormat mFormat;
		uint32_t mlWidth, mlHeight;
		uint32_t mlLevels;	// per face
		bool mbCube;		// six faces, face-major level order
		bool mbRenderTarget;
	};

	struct cKvGpuSampler
	{
		cKvGpuSampler() : mbClampS(false), mbClampT(false), mbNearest(false),
			mbMipMaps(false) {}
		bool operator==(const cKvGpuSampler& a) const
		{
			return mbClampS == a.mbClampS && mbClampT == a.mbClampT &&
				mbNearest == a.mbNearest && mbMipMaps == a.mbMipMaps;
		}
		bool mbClampS, mbClampT, mbNearest, mbMipMaps;
	};

	struct cKvGpuRect
	{
		cKvGpuRect() : x(0), y(0), w(0), h(0) {}
		cKvGpuRect(int ax, int ay, int aw, int ah) : x(ax), y(ay), w(aw), h(ah) {}
		bool operator==(const cKvGpuRect& a) const
		{ return x == a.x && y == a.y && w == a.w && h == a.h; }
		int x, y, w, h;
	};

	struct cKvGpuPipelineState
	{
		cKvGpuPipelineState();
		bool operator==(const cKvGpuPipelineState& a) const;
		bool mbDepthTest, mbDepthWrite, mbCull, mbBlend, mbPolygonOffset;
		bool mvColorWrite[4];
		eDepthTestFunc mDepthFunc;
		eCullMode mCullMode;
		eBlendFunc mBlendSrcColor, mBlendDstColor, mBlendSrcAlpha, mBlendDstAlpha;
		float mfPolygonOffsetBias, mfPolygonOffsetSlope;
		cKvGpuRect mViewport;
		cKvGpuRect mScissor;	// always valid, already inside the viewport
	};

	// The shader parameters that the GPU's library reads. A place in an array
	// each, because comparing the names for every draw takes too long.
	enum eKvGpuUniform
	{
		eKvGpuUniform_ActiveLightCount,
		eKvGpuUniform_Alpha,
		eKvGpuUniform_AuxMode,
		eKvGpuUniform_BlendMode,
		eKvGpuUniform_BoxAmbient,
		eKvGpuUniform_Coverage,
		eKvGpuUniform_DistortionAlpha,
		eKvGpuUniform_DistortionTimeBlend,
		eKvGpuUniform_EmissionOnly,
		eKvGpuUniform_FogColor,
		eKvGpuUniform_FogEnabled,
		eKvGpuUniform_FogFalloff,
		eKvGpuUniform_FogStartLength,
		eKvGpuUniform_HasDiffuse,
		eKvGpuUniform_IlluminationAmount,
		eKvGpuUniform_InverseGamma,
		eKvGpuUniform_LightColor0,
		eKvGpuUniform_LightDirectionCone0,
		eKvGpuUniform_LightFalloffModes,
		eKvGpuUniform_LightPositionRadius0,
		eKvGpuUniform_RadialBlur,
		eKvGpuUniform_SepiaAmount,
		eKvGpuUniform_SkyBoxColor,
		eKvGpuUniform_SourceAlpha,
		eKvGpuUniform_UvMatrix,
		eKvGpuUniform_Count	// every other one
	};
	eKvGpuUniform KvGpuFindUniform(const std::string& asName);

	struct cKvGpuUniform
	{
		std::string msName;
		eKvGpuUniform mPlace;
		uint32_t mlCount;	// floats: 1..4, or 16 for a row-major matrix
		float mvValue[16];
	};
	typedef std::vector<cKvGpuUniform> tKvGpuUniformVec;

	struct cKvGpuDrawCall
	{
		static const int kMaxTextures = 8;
		eKvGpuProgram mProgram;
		cKvGpuPipelineState mState;
		uint32_t mlMesh;	// 0: vertices and indices below are transient
		const cKvGpuVertex* mpVertices;
		uint32_t mlVertexCount;
		const uint16_t* mpIndices;
		uint32_t mlIndexCount;
		uint32_t mlFirstIndex;	// of mlMesh, a multiple of 32
		uint32_t mvTextures[kMaxTextures];	// 0: none
		cKvGpuSampler mvSamplers[kMaxTextures];
		float mvProjection[16];	// row major, column vectors
		float mvModelView[16];
		const tKvGpuUniformVec* mpUniforms;
	};

	// Work of the GPU since the last call.
	struct cKvGpuCounters
	{
		uint64_t mlVertices, mlTrianglesIn, mlTrianglesDrawn, mlFragments, mlShaded, mlWritten, mlTexels, mlCommandWords;
	};

	// Where the time goes. All values count up from the start; the counters of
	// the GPU wrap at 32 bits.
	struct cKvGpuTimes
	{
		static const int kCounters = 15;	// PERF_CYCLES to PERF_AXI_WRITE
		uint64_t mlGpuWait, mlScreenWait;	// microseconds the CPU was blocked
		uint32_t mvCounters[kCounters];
	};

	// Everything below the engine's abstract graphics classes. Implementations:
	// the null device (counts only) and the kvgpu device (libkvgpu).
	class iKvGpuDevice
	{
	public:
		virtual ~iKvGpuDevice() {}
		virtual const char* GetName() const = 0;
		virtual bool Init(uint32_t alDisplayWidth, uint32_t alDisplayHeight) = 0;

		virtual uint32_t CreateTexture(const cKvGpuTextureDesc& aDesc,
			const cKvGpuTextureLevel* apLevels) = 0;
		// RGBA8 textures only, tightly packed source rows of alPitch bytes.
		virtual void UpdateTexture(uint32_t alTexture, uint32_t alLevel,
			const cKvGpuRect& aRect, const void* apPixels, uint32_t alPitch) = 0;
		virtual void DestroyTexture(uint32_t alTexture) = 0;

		virtual uint32_t CreateMesh(const cKvGpuVertex* apVertices,
			uint32_t alVertexCount, const uint16_t* apIndices,
			uint32_t alIndexCount) = 0;
		virtual void DestroyMesh(uint32_t alMesh) = 0;

		// Texture 0 is the display. Color and depth of a target survive
		// switching away from it and back.
		virtual void SetTarget(uint32_t alTexture) = 0;
		virtual void Clear(const cKvGpuRect& aRect, bool abColor,
			const float* apColor, bool abDepth, float afDepth) = 0;
		virtual void Draw(const cKvGpuDrawCall& aCall) = 0;
		virtual void CopyTarget(uint32_t alTexture, const cKvGpuRect& aSource,
			int alDestX, int alDestY, bool abPresented) = 0;
		virtual bool ReadPresented(unsigned char* apRgba,
			const cKvGpuRect& aSource) = 0;
		// Starts the work recorded so far; Present() does it as well.
		virtual void Flush() {}
		virtual void Present() = 0;
		virtual void WaitIdle() = 0;
		// Finishes all work first. False: this device does not count.
		virtual bool TakeCounters(cKvGpuCounters&) { return false; }
		// Costs almost nothing and waits for nothing. False: no times.
		virtual bool GetTimes(cKvGpuTimes&) { return false; }
		// Part of the current target, for looking into differences. False: the
		// target is the display or smaller.
		virtual bool ReadTarget(unsigned char*, const cKvGpuRect&) { return false; }
		// The parts of a compare device, NULL after the last one.
		virtual iKvGpuDevice* GetPart(size_t) { return NULL; }
	};

	// Counts what reaches the device. Written as one CSV row per frame when
	// KVGPU_STATS_CSV names a file.
	struct cKvGpuFrameStats
	{
		cKvGpuFrameStats() { Reset(); }
		void Reset();
		uint32_t mlDraws, mlGuiDraws, mlTriangles, mlGuiTriangles;
		uint32_t mlStateChanges, mlProgramChanges, mlTextureChanges;
		uint32_t mlTargetChanges, mlClears, mlCopies;
		uint32_t mlTextureUploads, mlMeshUploads, mlTransientVertices;
		uint64_t mlTextureUploadBytes, mlMeshUploadBytes;
		uint32_t mvProgramDraws[eKvGpuProgram_Count];
		// Microseconds between two pictures and those of them spent waiting. A
		// picture's work runs on the GPU while the CPU prepares the next one, so
		// the counters belong to the time, not to exactly this picture.
		uint32_t mlFrameTime, mlGpuWait, mlScreenWait;
		uint32_t mvCounters[cKvGpuTimes::kCounters];
	};

	const char* KvGpuProgramName(eKvGpuProgram aProgram);
	// Column names and one row of values, comma separated, no line end.
	const char* KvGpuFrameStatsCsvHeader();
	void KvGpuWriteFrameStatsCsv(FILE* apFile, const cKvGpuFrameStats& aStats);
	iKvGpuDevice* CreateKvGpuNullDevice();
	// "null", "gl" (reference, only in test builds) or a libkvgpu backend.
	// "A+B": both, see below.
	iKvGpuDevice* CreateKvGpuDevice(const char* apName);
	// Passes everything on to apDevice, which it owns, and writes statistics
	// about the drawing work to a JSON file. The file holds numbers only: no
	// names, no pictures, nothing that could come from the game's content.
	iKvGpuDevice* CreateKvGpuReportDevice(iKvGpuDevice* apDevice, const char* apPath);
	// Draws everything on all the given devices, which it owns, and shows the
	// first. One run of the game then gives pictures that can be compared: two
	// runs are not drawn in exactly the same order, because the engine sorts by
	// addresses in places. KVGPU_TRACE="FIRST LAST" compares the scene after
	// every draw of these frames and logs the first draw of a frame after which
	// more than 200 pixels differ by more than 8.
	iKvGpuDevice* CreateKvGpuCompareDevice(const std::vector<iKvGpuDevice*>& avDevices);
#if defined(HPL2_KVGPU_GL_REFERENCE)
	iKvGpuDevice* CreateKvGpuGlReferenceDevice();
#endif
}
#endif // HPL_KVGPU_DEVICE_H
