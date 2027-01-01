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

#ifndef HPL_POSTEFFECT_COLOR_GRADING_H
#define HPL_POSTEFFECT_COLOR_GRADING_H

#include "graphics/PostEffect.h"

#include <map>
#include <vector>

namespace hpl {

	//------------------------------------------

	/**
	 * Colour grading of A Machine for Pigs. The game stores a cube of n*n*n
	 * colours as a picture of n by n*n pixels. Only the forward renderer draws
	 * it, and only the part that treats the colour channels separately: the
	 * diagonal of the cube gives one curve for each channel.
	 */
	class cPostEffectParams_ColorGrading : public iPostEffectParams
	{
	public:
		cPostEffectParams_ColorGrading() : iPostEffectParams("ColorGrading"),
			mfCrossFadeAlpha(0), mbIsReinitialisation(false) {}

		kPostEffectParamsClassInit(cPostEffectParams_ColorGrading)

		tString msTextureFile1;
		tString msTextureFile2;		// shown when mfCrossFadeAlpha is 1
		float mfCrossFadeAlpha;
		bool mbIsReinitialisation;	// forget the pictures of the last map
	};

	//------------------------------------------

	class cPostEffectType_ColorGrading : public iPostEffectType
	{
	public:
		cPostEffectType_ColorGrading(cGraphics *apGraphics, cResources *apResources);

		iPostEffect *CreatePostEffect(iPostEffectParams *apParams);
	};

	//------------------------------------------

	class cPostEffect_ColorGrading : public iPostEffect
	{
	public:
		typedef std::vector<float> tCurves;	// 256 * RGB, 0 to 1

		cPostEffect_ColorGrading(cGraphics *apGraphics, cResources *apResources, iPostEffectType *apType);
		~cPostEffect_ColorGrading();

		void SetCrossFadeAlpha(float afX);

	private:
		void OnSetActive(bool abX);
		void OnSetParams();
		iPostEffectParams *GetTypeSpecificParams() { return &mParams; }
		iTexture* RenderEffect(iTexture *apInputTexture, iFrameBuffer *apFinalTempBuffer);

		const tCurves& GetCurves(const tString& asFile);
		void Publish();

		cPostEffectParams_ColorGrading mParams;
		std::map<tString, tCurves> m_mapCurves;
	};
}
#endif // HPL_POSTEFFECT_COLOR_GRADING_H
