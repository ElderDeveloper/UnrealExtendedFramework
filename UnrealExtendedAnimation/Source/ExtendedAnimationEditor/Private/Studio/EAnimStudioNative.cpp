// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioNative.h"

#include "EAnimProgram.h"

#define LOCTEXT_NAMESPACE "EAnimStudioNative"

namespace EAnimStudio
{
	enum class EBinding : uint8 { Rig, Bank, Parts, Program, Quality, Validation, Settings };

	struct FNativeRoute
	{
		FName Screen;
		EBinding Binding;
		FName List;
		FText Label;
	};

	static TConstArrayView<FNativeRoute> AllRoutes()
	{
		// List names are the UPROPERTY arrays consumed by the asset editor's selection model.
		static const FNativeRoute Routes[] = {
			{ "rig",      EBinding::Rig,        "Roles", LOCTEXT("Screen_rig", "Rig binding") },
			{ "bank",     EBinding::Bank,       "Takes", LOCTEXT("Screen_bank", "Motion bank") },
			{ "parts",    EBinding::Parts,      "Parts", LOCTEXT("Screen_parts", "Parts & materials") },
			{ "graph",    EBinding::Program,    "States", LOCTEXT("Screen_graph", "State graph") },
			{ "rules",    EBinding::Program,    "Rules", LOCTEXT("Screen_rules", "Transition rules") },
			{ "layers",   EBinding::Program,    "Layers", LOCTEXT("Screen_layers", "Layer stack") },
			{ "mask",     EBinding::Program,    "Masks", LOCTEXT("Screen_mask", "Joint masks") },
			{ "time",     EBinding::Program,    "Cues", LOCTEXT("Screen_time", "Action timeline") },
			{ "ik",       EBinding::Program,    "Constraints", LOCTEXT("Screen_ik", "IK & warping") },
			{ "scene",    EBinding::Program,    "Roles", LOCTEXT("Screen_scene", "Context scenes") },
			{ "net",      EBinding::Program,    "Roles", LOCTEXT("Screen_net", "Network replay") },
			{ "physics",  EBinding::Program,    "Bodies", LOCTEXT("Screen_physics", "Ragdoll & recovery") },
			{ "face",     EBinding::Program,    "Channels", LOCTEXT("Screen_face", "Face & morphs") },
			{ "cloth",    EBinding::Program,    "Garments", LOCTEXT("Screen_cloth", "Cloth") },
			{ "profile",  EBinding::Quality,    NAME_None, LOCTEXT("Screen_profile", "Quality profile") },
			{ "crowd",    EBinding::Quality,    NAME_None, LOCTEXT("Screen_crowd", "Crowd profiler") },
			{ "replay",   EBinding::Program,    "Cues", LOCTEXT("Screen_replay", "Replay & compare") },
			{ "render",   EBinding::Bank,       "Takes", LOCTEXT("Screen_render", "Renderer & pages") },
			{ "valid",    EBinding::Validation, NAME_None, LOCTEXT("Screen_valid", "Validation") },
			{ "settings", EBinding::Settings,   NAME_None, LOCTEXT("Screen_settings", "Project settings") }
		};
		return Routes;
	}

	static const FNativeRoute* FindRoute(FName Screen)
	{
		for (const FNativeRoute& Route : AllRoutes())
			if (Route.Screen == Screen) return &Route;
		return nullptr;
	}

	TArray<FName> Screens()
	{
		TArray<FName> Result;
		Result.Reserve(AllRoutes().Num());
		for (const FNativeRoute& Route : AllRoutes()) Result.Add(Route.Screen);
		return Result;
	}

	FText Title(FName Screen)
	{
		const auto* Route = FindRoute(Screen);
		return Route ? Route->Label : FText::GetEmpty();
	}

	static UObject* Resolve(UObject* Asset, EBinding Binding)
	{
		if (!IsValid(Asset) || Asset->IsTemplate()) return nullptr;
		auto* Program = Cast<UEAnimMotionProgram>(Asset);
		auto* Bank = Program ? Program->Bank.Get() : Cast<UEAnimMotionBank>(Asset);
		auto* Part = Cast<UEAnimPart>(Asset);
		switch (Binding)
		{
		case EBinding::Rig:
			if (IsValid(Bank)) return Bank->Rig.Get();
			if (Part) return Part->Rig.Get();
			return Cast<UEAnimRigBinding>(Asset);
		case EBinding::Bank: return Bank;
		case EBinding::Parts:
			if (Part) return Part;
			return Bank;
		case EBinding::Program: return Program;
		case EBinding::Quality: return Program ? Program->Quality.Get() : Cast<UEAnimQualityProfile>(Asset);
		default: return nullptr;
		}
	}

	UObject* NativeAsset(UObject* Asset, FName Screen)
	{
		const auto* Route = FindRoute(Screen);
		UObject* Target = Route ? Resolve(Asset, Route->Binding) : nullptr;
		return IsValid(Target) && !Target->IsTemplate() ? Target : nullptr;
	}

	bool SupportsScreen(UObject* Asset, FName Screen)
	{
		return Screen == "valid" || Screen == "settings" || NativeAsset(Asset, Screen) != nullptr;
	}

	FName ScreenList(UObject* Asset, FName Screen)
	{
		const auto* Route = FindRoute(Screen);
		if (Asset && Asset->IsA<UEAnimPart>() && Screen == "parts") return "Sections";
		return Route ? Route->List : NAME_None;
	}
}

#undef LOCTEXT_NAMESPACE
