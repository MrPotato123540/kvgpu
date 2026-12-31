// SPDX-License-Identifier: Apache-2.0
// The test scenes through the kernel driver. On its fake device nothing is
// drawn; the driver must accept every list that the library makes.
#include <cstdio>

#include "scenes.h"

int main()
{
	using namespace kvgpu;
	int failures = 0;
	std::unique_ptr<Backend> backend = create_backend("drm");
	if(!backend) { printf("no kvgpu device\n"); return 1; }
	for(int scene = 0; scene < kSceneCount; ++scene)
	{
		std::vector<uint32_t> picture;
		for(int frame = 0; frame < 3; ++frame) render_scene(*backend, scene, 1280, 720, picture);
		printf("  scene %s: %s\n", kScenes[scene].name, backend->error().empty() ? "accepted" : backend->error().c_str());
		failures += !backend->error().empty();
	}
	return failures != 0;
}
