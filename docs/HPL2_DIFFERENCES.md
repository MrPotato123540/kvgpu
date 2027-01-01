# HPL2 in the two games

*A Machine for Pigs* was built on a later copy of HPL2 than *The Dark Descent*. This page lists what changed between the two copies and what we take over. `engine/HPL2` stays the only engine in this repository.

Compared: `HPL2/core` of [AmnesiaTheDarkDescent](https://github.com/FrictionalGames/AmnesiaTheDarkDescent) at `acc95cd` and of [AmnesiaAMachineForPigs](https://github.com/FrictionalGames/AmnesiaAMachineForPigs) at `88f378f`. About 150 files and 6,000 lines differ, most of them small.

**Result:** one shared engine is enough. Compiled against our HPL2 without any change, 16 of the game's source files fail, and every failure but two is a function or a class that is missing in the engine.

A change that would alter *The Dark Descent* hangs on a switch in `HPL2/core/include/engine/GameRules.h`. Only the other game turns it on. These rows are marked *switch*.

## Taken over, needed to compile the game

| Area | What was missing |
|---|---|
| Lights | Brightness and falloff as numbers, `GetFlickerOn`, `GetFadeProgress`, `GetColor` |
| Animation | Transitions between animations, animations that do not blend, fading the speed in and out, updating bones of hidden models |
| Models | `IsMeshCulled` |
| Screen effects | Colour grading with a lookup table |
| Sound | Volume for the enemies' hearing, sounds that keep playing out of range, access to the sound channel |
| Physics | Bodies that block path finding, characters that ignore movable "static" bodies, setting the last position |
| Particles | Flicker multiplier |
| Engine loop | Frame rate limit, times of logic and drawing |
| Helpers | Saving settings to a string, random points on a sphere, public `cFrustum::CollideSphere`, number of draw calls |

## Taken over, needed to behave correctly

| Area | Change | |
|---|---|---|
| Maps | `Brightness`, `Falloff`, `Active` and `Priority` attributes | *switch* |
| Materials | Illumination is squared | *switch* |
| Animation | Looping blends from the last key to the first | *switch* |
| Models | Collada: nodes of Z-up files are rotated, nameless nodes use their id | *switch* |
| Physics | Gravity 1.25 times as strong, other step height, stopping forgets the last position | *switch* |

## Done differently

| Area | In the original | Here |
|---|---|---|
| Colour grading | A 3D table, mixes the color channels | One curve per channel, read along the table's grey diagonal. Shifts between channels are lost |
| Light falloff | A number in the deferred light shader | A power of the attenuation curve. This is our assumption until we compare it with the real game |
| Infection effect | A screen effect of its own | Not drawn |
| Debug views | Light complexity and overdraw of the deferred renderer | Missing in the debug menu |
| Graphics settings | Several levels | Fixed, as the forward renderer has only one |

## Left out after checking

| Change | Reason |
|---|---|
| `SetIsOccluder` and the map attribute `IsOccluder` | Occlusion queries belong to the deferred renderer |
| Second illumination texture scaled by a timer, `SetShaderTimer` | The forward renderer has no texture slot for it. Such surfaces keep their first texture and do not pulse |
| Arrays and by-value strings in AngelScript | Our version of AngelScript already has both |
| Scale tracks, animated static models | No effect found in the game code |
| Nine rays per free path test, other node lists | Path finding of *The Dark Descent* works with the same data and costs less |
| Interface before the screen effects | Our frame has a fixed order |
| Outline data in fonts | Not drawn by the game code |

These rows were decided by reading the code and running generated scenes. The real game's files can still show that one of them is needed.

## Not needed from the start

| Change | Reason |
|---|---|
| Combining static objects, sorting and depth pass of the deferred renderer | We draw with the forward renderer, which has its own lists |
| Windows, macOS and XInput code | Linux only, input goes through SDL2 |
| FBX loader | Closed SDK, and the game's files are not FBX |
| Editor colour picker | Editor only |
| Encrypted files and buffers read in pieces | Not used by the published game |
| Vectors and matrices without initial values | Small gain, risk of random values |
| Removed line breaks for Chinese text | Would be a step back for *The Dark Descent* |
| Faster Collada loading | We already keep prepared models in a cache |
