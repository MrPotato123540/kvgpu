/*
 * Copyright © 2027 kvgpu contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#include "graphics/PostEffect_ColorGrading.h"

#include "graphics/Bitmap.h"
#include "graphics/Graphics.h"
#include "graphics/RendererVitaForward.h"
#include "math/Math.h"
#include "resources/BitmapLoaderHandler.h"
#include "resources/FileSearcher.h"
#include "resources/Resources.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"

namespace hpl {

	namespace {
		const char* const kNeutralFile = "colorgrading_base.png";

		// One curve for each channel from the grey diagonal of the cube. Empty if
		// the picture cannot be used.
		cPostEffect_ColorGrading::tCurves CurvesFromBitmap(cBitmap* apBitmap)
		{
			cPostEffect_ColorGrading::tCurves vCurves;
			const int lSize = apBitmap->GetWidth(), lBytes = apBitmap->GetBytesPerPixel();
			const ePixelFormat format = apBitmap->GetPixelFormat();
			const bool bBgr = format == ePixelFormat_BGR || format == ePixelFormat_BGRA;
			if(lSize < 2 || apBitmap->GetHeight() != lSize * lSize || apBitmap->IsCompressed() ||
				(!bBgr && format != ePixelFormat_RGB && format != ePixelFormat_RGBA)) return vCurves;

			const unsigned char* pData = apBitmap->GetData(0, 0)->mpData;
			vCurves.resize(256 * 3);
			for(int i = 0; i < 256; ++i)
			{
				const float fPlace = i / 255.0f * (lSize - 1);
				const int lLow = cMath::Min(static_cast<int>(fPlace), lSize - 2);
				const float fT = fPlace - lLow;
				for(int c = 0; c < 3; ++c)
				{
					const int lChannel = bBgr ? 2 - c : c;
					float vValue[2];
					for(int j = 0; j < 2; ++j)
					{
						const int k = lLow + j; // red across, green down, one square for each blue
						vValue[j] = pData[((k * lSize + k) * lSize + k) * lBytes + lChannel] / 255.0f;
					}
					vCurves[i * 3 + c] = vValue[0] * (1 - fT) + vValue[1] * fT;
				}
			}
			return vCurves;
		}
	}

	//-----------------------------------------------------------------------

	cPostEffectType_ColorGrading::cPostEffectType_ColorGrading(cGraphics *apGraphics, cResources *apResources) :
		iPostEffectType("ColorGrading", apGraphics, apResources)
	{
	}

	iPostEffect* cPostEffectType_ColorGrading::CreatePostEffect(iPostEffectParams*)
	{
		return hplNew( cPostEffect_ColorGrading, (mpGraphics, mpResources, this) );
	}

	//-----------------------------------------------------------------------

	cPostEffect_ColorGrading::cPostEffect_ColorGrading(cGraphics *apGraphics, cResources *apResources, iPostEffectType *apType) :
		iPostEffect(apGraphics, apResources, apType)
	{
		SetDisabled(true); // for the list of effects with their own pass
	}

	cPostEffect_ColorGrading::~cPostEffect_ColorGrading()
	{
	}

	//-----------------------------------------------------------------------

	const cPostEffect_ColorGrading::tCurves& cPostEffect_ColorGrading::GetCurves(const tString& asFile)
	{
		const tString sFile = cString::GetFileName(asFile);
		std::map<tString, tCurves>::iterator it = m_mapCurves.find(sFile);
		if(it != m_mapCurves.end()) return it->second;

		tCurves vCurves;
		const tWString sPath = sFile == "" ? _W("") : mpResources->GetFileSearcher()->GetFilePath(sFile);
		if(sPath != _W(""))
		{
			cBitmap* pBitmap = mpResources->GetBitmapLoaderHandler()->LoadBitmap(sPath, 0);
			if(pBitmap)
			{
				vCurves = CurvesFromBitmap(pBitmap);
				if(vCurves.empty()) Warning("Colour grading picture '%s' has an unknown layout\n", sFile.c_str());
				hplDelete(pBitmap);
			}
		}
		else if(sFile != "" && sFile != kNeutralFile)
		{
			vCurves = GetCurves(kNeutralFile); // most maps have none of their own
		}
		return m_mapCurves[sFile] = vCurves;
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ColorGrading::OnSetActive(bool)
	{
		Publish();
	}

	void cPostEffect_ColorGrading::OnSetParams()
	{
		if(mParams.mbIsReinitialisation) m_mapCurves.clear();
		Publish();
	}

	void cPostEffect_ColorGrading::SetCrossFadeAlpha(float afX)
	{
		if(mParams.mfCrossFadeAlpha == afX) return;
		mParams.mfCrossFadeAlpha = afX;
		Publish();
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ColorGrading::Publish()
	{
	#if defined(HPL2_FORWARD_RENDERER)
		tCurves vResult;
		if(mbActive)
		{
			const float fT = cMath::Clamp(mParams.mfCrossFadeAlpha, 0.0f, 1.0f);
			const tCurves vFrom = fT < 1 ? GetCurves(mParams.msTextureFile1) : tCurves();
			const tCurves vTo = fT > 0 ? GetCurves(mParams.msTextureFile2) : tCurves();
			if(!vFrom.empty() || !vTo.empty())
			{
				bool bNeutral = true;
				vResult.resize(256 * 3);
				for(size_t i = 0; i < vResult.size(); ++i)
				{
					const float fSame = static_cast<float>(i / 3) / 255.0f;
					vResult[i] = (vFrom.empty() ? fSame : vFrom[i]) * (1 - fT) + (vTo.empty() ? fSame : vTo[i]) * fT;
					if(cMath::Abs(vResult[i] - fSame) > 1.5f / 255.0f) bNeutral = false;
				}
				if(bNeutral) vResult.clear();
			}
		}
		static_cast<cRendererVitaForward*>(mpGraphics->GetRenderer(eRenderer_Main))->SetColorGrading(vResult);
	#endif
	}

	iTexture* cPostEffect_ColorGrading::RenderEffect(iTexture *apInputTexture, iFrameBuffer*)
	{
		return apInputTexture; // the forward renderer has drawn it
	}
}
