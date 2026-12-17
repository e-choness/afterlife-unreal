# NVIDIA WaveWorks 2.2 (local waves shaders)

From the WaveWorks library (https://github.com/NVIDIA-RTX/WaveWorks, library commit 1b2ea62), under the MIT licence in
`LICENSE.txt`. Only the shaders of the local waves simulation are kept, unchanged, in `Shaders`.

`tools/convert/waveworks.js` turns them into Unreal shader files in `Shaders/WaveWorks`; `Source/Afterlight/Private/AlWaves.cpp`
records the library's passes (`Source/Simulations/LocalWavesSimulation.hpp` upstream) into Unreal's render graph.
Changed for Unreal: parameters bound by name, the FFT size as a permutation, disturbances in one buffer
(`AlDisturb.usf`), damping beyond the pool's walls, and a coarse height read-back for what floats (`AlHeights.usf`).
