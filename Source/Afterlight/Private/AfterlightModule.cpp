#include "Modules/ModuleManager.h"
#include "Misc/Paths.h"
#include "ShaderCore.h"

// The materials' surfaces live in the project's Shaders folder.
class FAfterlightModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		AddShaderSourceDirectoryMapping(TEXT("/Afterlight"), FPaths::Combine(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), TEXT("Shaders")));
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FAfterlightModule, Afterlight, "Afterlight");
