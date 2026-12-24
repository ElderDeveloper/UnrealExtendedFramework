// Copyright Moon Punch Games. All Rights Reserved.

#pragma once
#include "CoreMinimal.h"

class UEAnimMotionProgram;
struct FEAnimRule;
class UEAnimRigBinding;
class UEAnimMotionBank;
class UEAnimPart;

// All editors edit the public asset arrays directly. Transient rows and graph nodes store IDs only.
namespace EAnimEditor
{
	enum class EChange { Add, Duplicate, Rename, Earlier, Later, Remove };

	struct FLinks
	{
		TArray<UEAnimMotionProgram*> Programs;
		// Banks whose takes require a rig role by name.
		TArray<UEAnimMotionBank*> Banks;
		TArray<FString> Descriptions;
		FString Blocker;
		// The blocker protects the record itself. Its ID can still change.
		bool bRemovalOnly = false;
		bool bNeedsReplacement = false;
	};

	TArray<FName> Lists(UObject* Asset);
	TArray<FName> Ids(UObject* Asset, FName List);
	// Pass the open program so an unsaved document follows edits to its bank and rig.
	FLinks Links(UObject* Asset, FName List, FName Id, UEAnimMotionProgram* Open = nullptr);
	FName Change(UObject* Asset, FName List, FName Id, EChange Edit, FName NewName = NAME_None, const FLinks* References = nullptr);
	// Blend a new rule like the others into its target, or like the program's first rule.
	void SeedBlend(const UEAnimMotionProgram& Program, FEAnimRule& Rule);
	FName Connect(UEAnimMotionProgram& Program, FName From, FName To);
	FName TriggerAt(UEAnimMotionProgram& Program, FName RuleId, double Seconds);
	bool Paint(UEAnimMotionProgram& Program, FName Mask, int32 Joint, float Weight, bool bFeather, bool bMirror);
	TConstArrayView<UClass*> AssetClasses();
	bool Validate(UObject* Asset, FString& Message);
	UObject* FindIssue(UObject* Asset, const FString& Message, FName& List, FName& Id);
	bool RebindPin(UEAnimMotionProgram& Program, FName Garment, int32 Pin, FName Driver);
	bool FillStarter(UEAnimMotionProgram& Program);
	bool UpgradeSource(UEAnimMotionProgram& Program,FString& Message);
	bool FillExample(UEAnimMotionProgram& Program, UEAnimRigBinding& Rig, UEAnimMotionBank& Bank, UEAnimPart& Part,
		bool bCharacter, FString& Error);
	bool InstallExample(UEAnimMotionProgram& Program, bool bCharacter, FString& Message);
}
