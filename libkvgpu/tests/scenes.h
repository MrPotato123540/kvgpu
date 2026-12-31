// SPDX-License-Identifier: Apache-2.0
// Small generated scenes that together use every part of the GPU. Shared by
// the model tests, the RTL simulation and the self test on the board.
#ifndef KVGPU_SCENES_H
#define KVGPU_SCENES_H

#include <memory>
#include <vector>

#include "../kvgpu.h"

namespace kvgpu {

struct SceneInfo { const char* name; const char* about; };
extern const SceneInfo kScenes[];
extern const int kSceneCount;

// Draws one frame of a scene into a 640x360 target, scales it to the display
// and presents it. picture receives the display, width * height RGBA8 pixels.
bool render_scene(Backend& backend, int scene, int display_width, int display_height, std::vector<uint32_t>& picture,
	std::vector<uint32_t>* commands = nullptr);

} // namespace kvgpu
#endif
