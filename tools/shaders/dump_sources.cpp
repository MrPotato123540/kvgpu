// SPDX-License-Identifier: GPL-3.0-or-later
// Print one forward shader of the engine. Kept out of model/ and rtl/, because
// it links engine code (GPL-3.0-or-later).
// usage: dump_sources PROGRAM_NUMBER vertex|fragment
#include "impl/VitaGxmForwardShaderSources.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv)
{
	if(argc != 3) return 2;
	hpl::cVitaGxmForwardShaderSourceView view;
	if(!hpl::VitaGxmGetForwardShaderSource(static_cast<hpl::eVitaGxmForwardProgram>(atoi(argv[1])),
		strcmp(argv[2], "vertex") == 0 ? hpl::eVitaGxmForwardStage_Vertex : hpl::eVitaGxmForwardStage_Fragment, view))
		return 1;
	fwrite(view.mpSource, 1, view.mlSourceSize, stdout);
	return 0;
}
