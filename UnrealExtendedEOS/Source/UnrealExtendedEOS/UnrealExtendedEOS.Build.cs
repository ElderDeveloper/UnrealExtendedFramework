// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class UnrealExtendedEOS : ModuleRules
{
	public UnrealExtendedEOS(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				ModuleDirectory
			}
			);
				
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Engine",
				"InputCore",
				"EnhancedInput",
				"OnlineSubsystem",
				"OnlineSubsystemUtils",
				"DeveloperSettings",
				// Base module: shared types, settings, UEEOSSubsystem base class, log category.
				// Public because the subsystem public headers derive from / expose these.
				"ExtendedEOSShared",
				// Public because the subsystem headers expose WITH_EOS_SDK-gated raw SDK types
				// (handle maps, id members). Dependent modules (Blueprints, Testing) that include
				// those headers must see WITH_EOS_SDK=1 and the SDK include path consistently, or
				// they hit C4668 / an ODR mismatch on the class layout.
				// EOSSDK brings the headers of the SDK that the engine links. The plugin has no copy of its own:
				// another version could declare what that library does not have.
				"EOSShared",
				"EOSSDK",
				// Public: the Blueprint library exposes FEFResult, and the subsystems propagate
				// EFCallContext so async nodes can tell their own results apart.
				"ExtendedFoundation"
			}
			);


		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"GameplayTags",
				"Slate",
				"SlateCore",
				"Json",
				"JsonUtilities",
				"Sockets",
				"OnlineSubsystemEOS",
				"VoiceChat",
				// FEOSVoiceChatDelegates::OnAudioInputDeviceStatusChanged: the only report of a failed
				// microphone capture (IVoiceChatUser has none). Same dependency OnlineSubsystemEOS takes.
				"EOSVoiceChat",
				// The voice component's local capture test (Unreal's own microphone stream).
				"AudioCapture",
				"AudioCaptureCore",
				"AudioMixer",
				// Received voice routed through the audio engine: audio bus patches (UAudioBusSubsystem, FPatchInput).
				"SignalProcessing"
			}
			);
		
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
			}
			);
	}
}
