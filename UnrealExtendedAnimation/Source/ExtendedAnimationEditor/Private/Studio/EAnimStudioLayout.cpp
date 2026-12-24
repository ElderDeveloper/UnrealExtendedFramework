// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioLayout.h"

#include "Misc/ConfigCacheIni.h"
#include "ScopedTransaction.h"

void UEAnimBoardLayout::Move(const FString& Section, const TMap<FString,FVector2D>& Before, const TMap<FString,FVector2D>& After, const FText& Reason)
{
	if (Before.OrderIndependentCompareEqual(After)) return;
	// The undo history keeps this object alive for as long as the step can be undone.
	auto* Step = NewObject<UEAnimBoardLayout>(GetTransientPackage(),NAME_None,RF_Transactional | RF_Transient);
	Step->Section = Section;
	Step->Nodes = Before;
	const FScopedTransaction Tx(Reason);
	Step->Modify();
	Step->Nodes = After;
	Step->Store();
}

void UEAnimBoardLayout::PostEditUndo()
{
	Super::PostEditUndo();
	Store();
}

void UEAnimBoardLayout::Store() const
{
	for (const auto& Node : Nodes) GConfig->SetVector2D(*Section,*Node.Key,Node.Value,GEditorPerProjectIni);
}
