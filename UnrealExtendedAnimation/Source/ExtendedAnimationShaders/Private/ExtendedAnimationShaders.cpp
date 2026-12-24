// Copyright Moon Punch Games. All Rights Reserved.

#include "EFFoundationVersion.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 3, "UnrealExtendedAnimation");

class FExtendedAnimationShadersModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		const FString VirtualRoot = TEXT("/Plugin/UnrealExtendedAnimation");
		if (!AllShaderSourceDirectoryMappings().Contains(VirtualRoot))
		{
			const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedAnimation"));
			check(Plugin.IsValid());
			AddShaderSourceDirectoryMapping(VirtualRoot, FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders")));
		}
	}
};

IMPLEMENT_MODULE(FExtendedAnimationShadersModule, ExtendedAnimationShaders)
