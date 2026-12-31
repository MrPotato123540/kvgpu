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

#include "impl/ResourcesKvGpu.h"

#include "graphics/Bitmap.h"
#include "impl/LowLevelGraphicsKvGpu.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hpl {

	namespace {
		bool GetBlockFormat(ePixelFormat aFormat, eKvGpuTextureFormat& aResult)
		{
			switch(aFormat)
			{
			case ePixelFormat_DXT1: aResult = eKvGpuTextureFormat_BC1; return true;
			case ePixelFormat_DXT2:
			case ePixelFormat_DXT3: aResult = eKvGpuTextureFormat_BC2; return true;
			case ePixelFormat_DXT4:
			case ePixelFormat_DXT5: aResult = eKvGpuTextureFormat_BC3; return true;
			default: return false;
			}
		}

		uint32_t LevelBytes(eKvGpuTextureFormat aFormat, uint32_t alW, uint32_t alH)
		{
			if(aFormat == eKvGpuTextureFormat_RGBA8) return alW * alH * 4u;
			const uint32_t blocks = ((alW + 3u) / 4u) * ((alH + 3u) / 4u);
			return blocks * (aFormat == eKvGpuTextureFormat_BC1 ? 8u : 16u);
		}

		int SourceBytes(ePixelFormat aFormat)
		{
			switch(aFormat)
			{
			case ePixelFormat_Alpha:
			case ePixelFormat_Luminance: return 1;
			case ePixelFormat_LuminanceAlpha: return 2;
			case ePixelFormat_RGB:
			case ePixelFormat_BGR: return 3;
			case ePixelFormat_RGBA:
			case ePixelFormat_BGRA: return 4;
			default: return 0;
			}
		}

		bool ConvertToRgba8(ePixelFormat aFormat, const unsigned char* s,
			size_t alPixels, std::vector<unsigned char>& avOut)
		{
			const int bytes = SourceBytes(aFormat);
			if(bytes == 0 || s == NULL) return false;
			avOut.resize(alPixels * 4u);
			unsigned char* d = alPixels ? &avOut[0] : NULL;
			for(size_t i = 0; i < alPixels; ++i, s += bytes, d += 4)
			{
				switch(aFormat)
				{
				case ePixelFormat_Alpha: d[0] = d[1] = d[2] = 255; d[3] = s[0]; break;
				case ePixelFormat_Luminance: d[0] = d[1] = d[2] = s[0]; d[3] = 255; break;
				case ePixelFormat_LuminanceAlpha: d[0] = d[1] = d[2] = s[0]; d[3] = s[1]; break;
				case ePixelFormat_RGB: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = 255; break;
				case ePixelFormat_BGR: d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255; break;
				case ePixelFormat_RGBA: memcpy(d, s, 4); break;
				default: d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3]; break;
				}
			}
			return true;
		}

		// 2x2 box filter; odd edges repeat the last texel.
		std::vector<unsigned char> HalveRgba8(const std::vector<unsigned char>& avIn,
			uint32_t alW, uint32_t alH)
		{
			const uint32_t w = std::max(1u, alW / 2u), h = std::max(1u, alH / 2u);
			std::vector<unsigned char> out(static_cast<size_t>(w) * h * 4u);
			for(uint32_t y = 0; y < h; ++y)
				for(uint32_t x = 0; x < w; ++x)
					for(uint32_t c = 0; c < 4; ++c)
					{
						const uint32_t x0 = std::min(x * 2u, alW - 1u), x1 = std::min(x * 2u + 1u, alW - 1u);
						const uint32_t y0 = std::min(y * 2u, alH - 1u), y1 = std::min(y * 2u + 1u, alH - 1u);
						const unsigned int sum = avIn[(static_cast<size_t>(y0) * alW + x0) * 4u + c] +
							avIn[(static_cast<size_t>(y0) * alW + x1) * 4u + c] +
							avIn[(static_cast<size_t>(y1) * alW + x0) * 4u + c] +
							avIn[(static_cast<size_t>(y1) * alW + x1) * 4u + c];
						out[(static_cast<size_t>(y) * w + x) * 4u + c] = static_cast<unsigned char>((sum + 2u) / 4u);
					}
			return out;
		}
	}

	//-----------------------------------------------------------------------
	// Texture
	//-----------------------------------------------------------------------

	cTextureKvGpu::cTextureKvGpu(const tString& asName, const tWString& asFullPath,
		eTextureType aType, eTextureUsage aUsage, cLowLevelGraphicsKvGpu* apGraphics)
		: iTexture(asName, asFullPath, aType, aUsage, apGraphics),
		  mpGraphics(apGraphics), mlFrame(0), mlLevels(1), mfTimeCount(0),
		  mfTimeDirection(1)
	{
		if(aType == eTextureType_Rect || aUsage == eTextureUsage_RenderTarget)
			mWrapS = mWrapT = mWrapR = eTextureWrap_ClampToEdge;
	}

	cTextureKvGpu::~cTextureKvGpu() { DestroyFrames(); }

	void cTextureKvGpu::DestroyFrames()
	{
		for(size_t i = 0; i < mvFrames.size(); ++i)
			mpGraphics->DestroyDeviceTexture(mvFrames[i]);
		mvFrames.clear();
		mlFrame = 0;
	}

	cKvGpuSampler cTextureKvGpu::GetSampler() const
	{
		cKvGpuSampler sampler;
		sampler.mbClampS = mWrapS != eTextureWrap_Repeat;
		sampler.mbClampT = mWrapT != eTextureWrap_Repeat;
		sampler.mbNearest = mFilter == eTextureFilter_Nearest;
		sampler.mbMipMaps = mlLevels > 1;
		return sampler;
	}

	uint32_t cTextureKvGpu::CreateDeviceTexture(cBitmap* const* apBitmaps,
		const int* apImages, int alFaces)
	{
		cBitmap* pFirst = apBitmaps[0];
		if(pFirst == NULL || pFirst->GetWidth() <= 0 || pFirst->GetHeight() <= 0 ||
			pFirst->GetDepth() > 1)
		{
			Error("[kvgpu] Texture '%s' has no usable 2D image.\n", msName.c_str());
			return 0;
		}
		cKvGpuTextureDesc desc;
		desc.mbCube = alFaces == 6;
		desc.mbRenderTarget = mUsage == eTextureUsage_RenderTarget;
		const bool compressed = GetBlockFormat(pFirst->GetPixelFormat(), desc.mFormat);
		const uint32_t fullW = static_cast<uint32_t>(pFirst->GetWidth());
		const uint32_t fullH = static_cast<uint32_t>(pFirst->GetHeight());

		// Texture quality: drop the largest levels while they stay big enough.
		uint32_t skip = 0;
		while(skip < mlSizeDownScaleLevel &&
			(!compressed || static_cast<int>(skip) + 1 < pFirst->GetNumOfMipMaps()) &&
			static_cast<int>(fullW >> (skip + 1)) >= mvMinDownScaleSize.x &&
			static_cast<int>(fullH >> (skip + 1)) >= mvMinDownScaleSize.y)
			++skip;
		desc.mlWidth = fullW >> skip;
		desc.mlHeight = fullH >> skip;

		uint32_t fullLevels = 1;
		while((std::max(desc.mlWidth, desc.mlHeight) >> fullLevels) > 0) ++fullLevels;
		if(!mbUseMipMaps || mType == eTextureType_Rect || desc.mbRenderTarget)
			desc.mlLevels = 1;
		else if(compressed)
			desc.mlLevels = std::min(fullLevels,
				static_cast<uint32_t>(std::max(1, pFirst->GetNumOfMipMaps() - static_cast<int>(skip))));
		else
			desc.mlLevels = fullLevels;

		std::vector<std::vector<unsigned char> > storage;
		storage.reserve(static_cast<size_t>(alFaces) * (desc.mlLevels + skip));
		std::vector<cKvGpuTextureLevel> levels;
		uint64_t total = 0;
		for(int face = 0; face < alFaces; ++face)
		{
			cBitmap* pBitmap = apBitmaps[face];
			if(pBitmap == NULL || pBitmap->GetWidth() != pFirst->GetWidth() ||
				pBitmap->GetHeight() != pFirst->GetHeight() ||
				pBitmap->GetPixelFormat() != pFirst->GetPixelFormat())
			{
				Error("[kvgpu] Texture '%s': cube faces differ.\n", msName.c_str());
				return 0;
			}
			for(uint32_t level = 0; level < desc.mlLevels + skip; ++level)
			{
				const uint32_t w = std::max(1u, fullW >> level), h = std::max(1u, fullH >> level);
				const uint32_t bytes = LevelBytes(desc.mFormat, w, h);
				cBitmapData* pData = static_cast<int>(level) < pBitmap->GetNumOfMipMaps()
					? pBitmap->GetData(apImages[face], static_cast<int>(level)) : NULL;
				cKvGpuTextureLevel out;
				out.mlBytes = bytes;
				if(compressed)
				{
					if(pData == NULL || pData->mpData == NULL ||
						pData->mlSize < static_cast<int>(bytes))
					{
						Error("[kvgpu] Texture '%s': level %u is incomplete.\n", msName.c_str(), level);
						return 0;
					}
					out.mpData = pData->mpData;
				}
				else
				{
					std::vector<unsigned char> pixels;
					const size_t needed = static_cast<size_t>(w) * h * SourceBytes(pFirst->GetPixelFormat());
					if(pData != NULL && pData->mpData != NULL && static_cast<size_t>(pData->mlSize) >= needed &&
						ConvertToRgba8(pFirst->GetPixelFormat(), pData->mpData, static_cast<size_t>(w) * h, pixels)) {}
					else if(level > 0 && !storage.empty())
						pixels = HalveRgba8(storage.back(), std::max(1u, fullW >> (level - 1)), std::max(1u, fullH >> (level - 1)));
					else
					{
						Error("[kvgpu] Texture '%s': pixel format %d is not supported.\n",
							msName.c_str(), static_cast<int>(pFirst->GetPixelFormat()));
						return 0;
					}
					storage.push_back(std::vector<unsigned char>());
					storage.back().swap(pixels);
					out.mpData = &storage.back()[0];
				}
				if(level < skip) continue;
				levels.push_back(out);
				total += bytes;
			}
		}
		const uint32_t id = mpGraphics->CreateDeviceTexture(desc, &levels[0], total);
		if(id == 0) return 0;
		mvSize = cVector3l(static_cast<int>(fullW), static_cast<int>(fullH), 1);
		mlLevels = desc.mlLevels;
		mPixelFormat = pFirst->GetPixelFormat();
		mbIsCompressed = compressed;
		mlMemorySize += static_cast<int>(total);
		return id;
	}

	bool cTextureKvGpu::CreateFromBitmap(cBitmap* apBitmap)
	{
		const int image = 0;
		const uint32_t id = CreateDeviceTexture(&apBitmap, &image, 1);
		if(id == 0) return false;
		DestroyFrames();
		mvFrames.push_back(id);
		return true;
	}

	bool cTextureKvGpu::CreateAnimFromBitmapVec(std::vector<cBitmap*>* apBitmaps)
	{
		DestroyFrames();
		for(size_t i = 0; i < apBitmaps->size(); ++i)
		{
			const int image = 0;
			const uint32_t id = CreateDeviceTexture(&(*apBitmaps)[i], &image, 1);
			if(id == 0) { DestroyFrames(); return false; }
			mvFrames.push_back(id);
		}
		return !mvFrames.empty();
	}

	bool cTextureKvGpu::CreateCubeFromBitmapVec(std::vector<cBitmap*>* apBitmaps)
	{
		cBitmap* faces[6];
		int images[6];
		for(int i = 0; i < 6; ++i)
		{
			if(apBitmaps->size() == 6) { faces[i] = (*apBitmaps)[i]; images[i] = 0; }
			else if(apBitmaps->size() == 1 && (*apBitmaps)[0]->GetNumOfImages() == 6)
			{ faces[i] = (*apBitmaps)[0]; images[i] = i; }
			else
			{
				Error("[kvgpu] Cube map '%s' needs six images.\n", msName.c_str());
				return false;
			}
		}
		const uint32_t id = CreateDeviceTexture(faces, images, 6);
		if(id == 0) return false;
		DestroyFrames();
		mvFrames.push_back(id);
		return true;
	}

	bool cTextureKvGpu::CreateFromRawData(const cVector3l& avSize,
		ePixelFormat aFormat, unsigned char* apData)
	{
		if(avSize.x <= 0 || avSize.y <= 0) return false;
		cKvGpuTextureDesc desc;
		desc.mlWidth = static_cast<uint32_t>(avSize.x);
		desc.mlHeight = static_cast<uint32_t>(avSize.y);
		desc.mbRenderTarget = mUsage == eTextureUsage_RenderTarget;
		cKvGpuTextureLevel level;
		level.mpData = NULL;
		level.mlBytes = desc.mlWidth * desc.mlHeight * 4u;
		std::vector<unsigned char> pixels;
		if(apData != NULL)
		{
			if(!ConvertToRgba8(aFormat, apData, static_cast<size_t>(desc.mlWidth) * desc.mlHeight, pixels))
			{
				Error("[kvgpu] Raw texture '%s': pixel format %d is not supported.\n",
					msName.c_str(), static_cast<int>(aFormat));
				return false;
			}
			level.mpData = &pixels[0];
		}
		const uint32_t id = mpGraphics->CreateDeviceTexture(desc, &level, apData ? level.mlBytes : 0);
		if(id == 0) return false;
		DestroyFrames();
		mvFrames.push_back(id);
		mvSize = cVector3l(avSize.x, avSize.y, 1);
		mlLevels = 1;
		mPixelFormat = aFormat;
		mbIsCompressed = false;
		mlMemorySize = static_cast<int>(level.mlBytes);
		return true;
	}

	void cTextureKvGpu::SetRawData(int alLevel, const cVector3l& avOffset,
		const cVector3l& avSize, ePixelFormat aFormat, void* apData)
	{
		std::vector<unsigned char> pixels;
		if(mvFrames.empty() || avSize.x <= 0 || avSize.y <= 0 || avOffset.x < 0 || avOffset.y < 0 ||
			avOffset.x + avSize.x > std::max(1, mvSize.x >> alLevel) ||
			avOffset.y + avSize.y > std::max(1, mvSize.y >> alLevel) || mbIsCompressed ||
			!ConvertToRgba8(aFormat, static_cast<unsigned char*>(apData),
				static_cast<size_t>(avSize.x) * avSize.y, pixels))
		{
			mpGraphics->ReportUnsupported("SetRawData");
			return;
		}
		mpGraphics->UpdateDeviceTexture(GetDeviceTexture(), static_cast<uint32_t>(alLevel),
			cKvGpuRect(avOffset.x, avOffset.y, avSize.x, avSize.y), &pixels[0]);
	}

	void cTextureKvGpu::Update(float afTimeStep)
	{
		if(mvFrames.size() <= 1) return;
		const float count = static_cast<float>(mvFrames.size());
		mfTimeCount += afTimeStep * (1.0f / std::max(mfFrameTime, 0.0001f)) * mfTimeDirection;
		if(mAnimMode == eTextureAnimMode_Loop)
		{
			mfTimeCount = std::fmod(mfTimeCount, count);
			if(mfTimeCount < 0) mfTimeCount += count;
		}
		else if(mfTimeDirection > 0 && mfTimeCount >= count)
		{
			mfTimeCount = count - 1.0f;
			mfTimeDirection = -1.0f;
		}
		else if(mfTimeDirection < 0 && mfTimeCount < 0)
		{
			mfTimeCount = 1.0f;
			mfTimeDirection = 1.0f;
		}
		mlFrame = std::min(mvFrames.size() - 1, static_cast<size_t>(std::max(0.0f, mfTimeCount)));
	}

	void cTextureKvGpu::NextFrame()
	{
		if(mvFrames.empty()) return;
		mlFrame = (mlFrame + 1) % mvFrames.size();
		mfTimeCount = static_cast<float>(mlFrame);
	}

	void cTextureKvGpu::PrevFrame()
	{
		if(mvFrames.empty()) return;
		mlFrame = (mlFrame + mvFrames.size() - 1) % mvFrames.size();
		mfTimeCount = static_cast<float>(mlFrame);
	}

	float cTextureKvGpu::GetT() { return mfTimeCount - std::floor(mfTimeCount); }

	//-----------------------------------------------------------------------
	// Frame buffer
	//-----------------------------------------------------------------------

	void cFrameBufferKvGpu::SetTexture2D(int alColorIdx, iTexture* apTexture, int alMip)
	{
		if(alColorIdx != 0 || alMip != 0)
		{
			Error("[kvgpu] Frame buffer '%s': only color 0, level 0.\n", msName.c_str());
			return;
		}
		mpColorBuffer[0] = apTexture;
		if(apTexture) mvSize = apTexture->GetSizeInt2D();
	}
	void cFrameBufferKvGpu::SetTexture3D(int, iTexture*, int, int)
	{ Error("[kvgpu] Frame buffer '%s': no 3D targets.\n", msName.c_str()); }
	void cFrameBufferKvGpu::SetTextureCubeMap(int, iTexture*, int, int)
	{ Error("[kvgpu] Frame buffer '%s': no cube targets.\n", msName.c_str()); }
	void cFrameBufferKvGpu::SetDepthTexture2D(iTexture*, int)
	{ Error("[kvgpu] Frame buffer '%s': no depth textures.\n", msName.c_str()); }
	void cFrameBufferKvGpu::SetDepthTextureCubeMap(iTexture*, int, int)
	{ Error("[kvgpu] Frame buffer '%s': no depth cube targets.\n", msName.c_str()); }

	void cFrameBufferKvGpu::SetDepthStencilBuffer(iDepthStencilBuffer* apBuffer)
	{
		mpDepthBuffer = apBuffer;
		mpStencilBuffer = apBuffer;
	}

	uint32_t cFrameBufferKvGpu::GetDeviceTexture() const
	{
		cTextureKvGpu* pTexture = dynamic_cast<cTextureKvGpu*>(mpColorBuffer[0]);
		return pTexture ? pTexture->GetDeviceTexture() : 0;
	}

	bool cFrameBufferKvGpu::CompileAndValidate()
	{
		return GetDeviceTexture() != 0 && mvSize.x > 0 && mvSize.y > 0;
	}

	//-----------------------------------------------------------------------
	// Program
	//-----------------------------------------------------------------------

	namespace {
		eKvGpuProgram ProgramFromName(const tString& asName)
		{
			static const struct { const char* mpName; eKvGpuProgram mProgram; } table[] = {
				{ "VitaForwardSolid", eKvGpuProgram_Solid },
				{ "VitaForwardSolidFastLightMath", eKvGpuProgram_Solid },
				{ "VitaForwardLitDecal", eKvGpuProgram_LitDecal },
				{ "VitaForwardTranslucent", eKvGpuProgram_Translucent },
				{ "VitaForwardSkyBox", eKvGpuProgram_SkyBox },
				{ "VitaForwardSceneComposite", eKvGpuProgram_SceneComposite },
				{ "VitaForwardSceneEffectsComposite", eKvGpuProgram_SceneEffectsComposite },
				{ "VitaForwardImageTrailAccum", eKvGpuProgram_ImageTrailAccum }
			};
			for(size_t i = 0; i < sizeof(table) / sizeof(table[0]); ++i)
				if(asName == table[i].mpName) return table[i].mProgram;
			return eKvGpuProgram_Unsupported;
		}
	}

	cGpuProgramKvGpu::cGpuProgramKvGpu(const tString& asName,
		cLowLevelGraphicsKvGpu* apGraphics)
		: iGpuProgram(asName, eGpuProgramFormat_CG), mpGraphics(apGraphics),
		  mProgram(ProgramFromName(asName)) {}

	cGpuProgramKvGpu::~cGpuProgramKvGpu() { mpGraphics->OnProgramDestroyed(this); }

	bool cGpuProgramKvGpu::Link()
	{
		if(mProgram == eKvGpuProgram_Unsupported)
			Log("[kvgpu] Program '%s' has no hardware mode; its draws are skipped.\n", msName.c_str());
		return true;
	}

	void cGpuProgramKvGpu::Bind() { mpGraphics->SetCurrentProgram(this); }
	void cGpuProgramKvGpu::UnBind() { mpGraphics->SetCurrentProgram(NULL); }

	int cGpuProgramKvGpu::GetVariableId(const tString& asName)
	{
		for(size_t i = 0; i < mvUniforms.size(); ++i)
			if(mvUniforms[i].msName == asName)
			{
				for(size_t id = 0; id < mvIdToUniform.size(); ++id)
					if(mvIdToUniform[id] == static_cast<int>(i)) return static_cast<int>(id);
			}
		int id = 0;
		while(id < static_cast<int>(mvIdToUniform.size()) && mvIdToUniform[id] >= 0) ++id;
		return GetVariableAsId(asName, id) ? id : -1;
	}

	bool cGpuProgramKvGpu::GetVariableAsId(const tString& asName, int alId)
	{
		if(alId < 0) return false;
		int index = -1;
		for(size_t i = 0; i < mvUniforms.size(); ++i)
			if(mvUniforms[i].msName == asName) index = static_cast<int>(i);
		if(index < 0)
		{
			cKvGpuUniform uniform;
			uniform.msName = asName;
			uniform.mPlace = KvGpuFindUniform(asName);
			uniform.mlCount = 0;
			memset(uniform.mvValue, 0, sizeof(uniform.mvValue));
			index = static_cast<int>(mvUniforms.size());
			mvUniforms.push_back(uniform);
		}
		if(static_cast<int>(mvIdToUniform.size()) <= alId) mvIdToUniform.resize(alId + 1, -1);
		mvIdToUniform[alId] = index;
		return true;
	}

	bool cGpuProgramKvGpu::Set(int alVarId, const float* apValues, uint32_t alCount)
	{
		if(alVarId < 0 || alVarId >= static_cast<int>(mvIdToUniform.size()) ||
			mvIdToUniform[alVarId] < 0) return false;
		cKvGpuUniform& uniform = mvUniforms[mvIdToUniform[alVarId]];
		uniform.mlCount = alCount;
		memcpy(uniform.mvValue, apValues, alCount * sizeof(float));
		return true;
	}

	bool cGpuProgramKvGpu::SetInt(int alVarId, int alX)
	{ const float v = static_cast<float>(alX); return Set(alVarId, &v, 1); }
	bool cGpuProgramKvGpu::SetFloat(int alVarId, float afX) { return Set(alVarId, &afX, 1); }
	bool cGpuProgramKvGpu::SetVec2f(int alVarId, float afX, float afY)
	{ const float v[2] = { afX, afY }; return Set(alVarId, v, 2); }
	bool cGpuProgramKvGpu::SetVec3f(int alVarId, float afX, float afY, float afZ)
	{ const float v[3] = { afX, afY, afZ }; return Set(alVarId, v, 3); }
	bool cGpuProgramKvGpu::SetVec4f(int alVarId, float afX, float afY, float afZ, float afW)
	{ const float v[4] = { afX, afY, afZ, afW }; return Set(alVarId, v, 4); }
	bool cGpuProgramKvGpu::SetMatrixf(int alVarId, const cMatrixf& aMtx)
	{ return Set(alVarId, aMtx.v, 16); }
	bool cGpuProgramKvGpu::SetMatrixf(int, eGpuShaderMatrix, eGpuShaderMatrixOp)
	{
		mpGraphics->ReportUnsupported("SetMatrixf from the fixed-function matrix stack");
		return false;
	}
}
