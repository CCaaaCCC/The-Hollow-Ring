#pragma once

#include <string>

// Runs the CPU-only simulation regression suite without creating a D3D device.
int RunSurvivalGameSelfTest(const std::string& cmdLine);
