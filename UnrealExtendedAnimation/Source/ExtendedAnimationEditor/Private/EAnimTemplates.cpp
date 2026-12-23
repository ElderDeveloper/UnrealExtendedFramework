// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimRecords.h"

#include "AssetToolsModule.h"
#include "EAnimProgram.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "Motion/EAnimImporter.h"
#include "ScopedTransaction.h"

namespace EAnimEditor
{
	bool FillExample(UEAnimMotionProgram& Program, UEAnimRigBinding& Rig, UEAnimMotionBank& Bank, UEAnimPart& Part,
		bool bCharacter, FString& Error)
	{
		if (!FEAnimMotion::MakeFixture(Rig,Bank,bCharacter,Error) || !FEAnimMotion::MakeFixturePart(Rig,Part,Error))
			return false;
		auto& Slot = Bank.Parts.AddDefaulted_GetRef();
		Slot.Id = TEXT("body");
		Slot.Part = &Part;
		Program.Bank = &Bank;
		if (!Program.PopulateFromBank()) return false;
		if (bCharacter)
		{
			auto& Group = Program.Groups.AddDefaulted_GetRef();
			Group.Id = TEXT("upper");
			Group.Entry = TEXT("reach");
			auto& Arm = Program.Layers.AddDefaulted_GetRef();
			Arm.Id = TEXT("arm");
			Arm.Mask = TEXT("right");
			auto& Mask = Program.Masks.AddDefaulted_GetRef();
			Mask.Id = Arm.Mask;
			Mask.Weights.Add(TEXT("upper_arm_r"),1.f);
			Mask.Weights.Add(TEXT("hand_r"),.75f);
			Program.States[1].Group = Group.Id;
			Program.States[1].Layer = Arm.Id;
			auto& Hit = Program.Rules.AddDefaulted_GetRef();
			Hit.Id = TEXT("restart_reach");
			Hit.From = Group.Entry;
			Hit.To = Group.Entry;
			Hit.Trigger = TEXT("Hit");
			auto& Grip = Program.Cues.AddDefaulted_GetRef();
			Grip.Id = TEXT("grip");
			Grip.State = Group.Entry;
			Grip.bWindow = true;
			Grip.Time = .35;
			Grip.End = .55;
			Grip.Claim = TEXT("tool");
		}
		return Validate(&Program,Error);
	}

	template<typename T>
	static T* NewSibling(const FString& Package,const TCHAR* Suffix)
	{
		FString Path,Name;
		FAssetToolsModule::GetModule().Get().CreateUniqueAssetName(Package,Suffix,Path,Name);
		return NewObject<T>(CreatePackage(*Path),*Name,RF_Transactional);
	}

	bool InstallExample(UEAnimMotionProgram& Program,bool bCharacter,FString& Message)
	{
		const FString Package = Program.GetOutermost()->GetName();
		if (!Program.IsAsset() || !FPackageName::IsValidLongPackageName(Package,false))
		{
			Message = TEXT("Create a program in a writable content folder first.");
			return false;
		}
		if (Program.Bank || !Program.Entry.IsNone())
		{
			Message = TEXT("Templates need a blank program. Create a new Motion Program in the Content Browser.");
			return false;
		}
		for (FName List : Lists(&Program))
		{
			if (!Ids(&Program,List).IsEmpty())
			{
				Message = TEXT("Templates leave existing records unchanged. Start from a blank program.");
				return false;
			}
		}
		TStrongObjectPtr<UEAnimRigBinding> Rig(NewSibling<UEAnimRigBinding>(Package,TEXT("_Rig")));
		TStrongObjectPtr<UEAnimMotionBank> Bank(NewSibling<UEAnimMotionBank>(Package,TEXT("_Bank")));
		TStrongObjectPtr<UEAnimPart> Part(NewSibling<UEAnimPart>(Package,TEXT("_Part")));
		TStrongObjectPtr<UEAnimMotionProgram> Staged(NewObject<UEAnimMotionProgram>());
		if (!FillExample(*Staged,*Rig,*Bank,*Part,bCharacter,Message)) return false;
		FEAnimImporter::Publish(Rig.Get());
		FEAnimImporter::Publish(Part.Get());
		FEAnimImporter::Publish(Bank.Get());
		const FScopedTransaction Tx(NSLOCTEXT("EAnim","Template","Apply motion template"));
		Program.Modify();
		Program.Bank = Bank.Get();
		Program.Entry = Staged->Entry;
		Program.States = MoveTemp(Staged->States);
		Program.Rules = MoveTemp(Staged->Rules);
		Program.Cues = MoveTemp(Staged->Cues);
		Program.Layers = MoveTemp(Staged->Layers);
		Program.Groups = MoveTemp(Staged->Groups);
		Program.Masks = MoveTemp(Staged->Masks);
		Program.PostEditChange();
		Message = TEXT("Created a rig, bank and part alongside the program. Choose Save All to keep the set.");
		return true;
	}
}
