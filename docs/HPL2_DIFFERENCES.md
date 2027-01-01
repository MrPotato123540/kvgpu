# HPL2 in the two games

*A Machine for Pigs* was built on a later copy of HPL2 than *The Dark Descent*. This page lists what changed between the two copies and what we take over. `engine/HPL2` stays the only engine in this repository.

Compared: `HPL2/core` of [AmnesiaTheDarkDescent](https://github.com/FrictionalGames/AmnesiaTheDarkDescent) at `acc95cd` and of [AmnesiaAMachineForPigs](https://github.com/FrictionalGames/AmnesiaAMachineForPigs) at `88f378f`. About 150 files and 6,000 lines differ, most of them small.

**Result:** one shared engine is enough. Compiled against our HPL2 without any change, 16 of the game's source files fail, and every failure but two is a function or a class that is missing in the engine.

A change that would alter *The Dark Descent* gets a switch that only the other game turns on. These are marked *switch*.

## Needed to compile the game

| Area | What is missing |
|---|---|
| Lights | Brightness and falloff as numbers, `GetFlickerOn`, `GetFadeProgress`, `GetColor` |
| Animation | Transitions between animations, animations that do not blend, fading the speed in and out, updating bones of hidden models |
| Models | `SetIsOccluder`, `SetShaderTimer`, `IsMeshCulled` |
| Screen effects | Colour grading with a lookup table |
| Sound | Volume for the enemies' hearing, sounds that keep playing out of range, access to the sound channel |
| Physics | Bodies that block path finding, characters that ignore movable "static" bodies, setting the last position |
| Particles | Flicker multiplier |
| Engine loop | Frame rate limit, times of logic and drawing |
| Helpers | Saving settings to a string, random points on a sphere, public `cFrustum::CollideSphere`, number of draw calls |
| Debug views | Light complexity and overdraw belong to the deferred renderer. The game's debug menu goes without them |

## Needed to read the game's files and behave correctly

| Area | Change | |
|---|---|---|
| Maps | `Brightness`, `Falloff`, `Active`, `Priority` and `IsOccluder` attributes | New attributes, old maps do not have them |
| Scripts | Arrays and by-value strings in AngelScript | *switch* |
| Materials | A second illumination texture that is scaled by a timer | New texture slot |
| Materials | Illumination is squared | *switch* |
| Animation | Scale tracks, looping between last and first key | New track type; looping is a *switch* |
| Static models | May play an animation | *switch* |
| Physics | Gravity 1.25 times as strong, lower step height | *switch* |
| Path finding | Nine rays per free path test, other node lists | *switch* |
| Drawing order | Interface is drawn before the screen effects | *switch* |
| Fonts | Outline data | New field |

Every row is checked against the game code when it is ported. Rows that turn out to have no effect are dropped.

## Not needed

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
