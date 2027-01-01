// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class UnrealExtendedEOS : ModuleRules
{
	public UnrealExtendedEOS(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// EOS SDK Include path from Thirdparty
		string ThirdPartyPath = Path.Combine(ModuleDirectory, "..", "..", "Thirdparty", "EOS", "SDK", "Include");

		PublicIncludePaths.AddRange(
			new string[] {
				ModuleDirectory
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				ThirdPartyPath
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
