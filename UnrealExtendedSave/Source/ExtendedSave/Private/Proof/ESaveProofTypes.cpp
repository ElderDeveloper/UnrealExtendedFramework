// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveProofTypes.h"

#include "Components/SceneComponent.h"
#include "ESaveTypes.h"

#define LOCTEXT_NAMESPACE "ESaveProof"

namespace ESaveProofPrivate
{
	FESaveProofStack MakeStack(const FName Item, const int32 Amount)
	{
		FESaveProofStack Stack;
		Stack.Item = Item;
		Stack.Amount = Amount;
		Stack.Weight = Amount / 3.0;
		Stack.Notes.Add(FString::Printf(TEXT("%d in a box"), Amount));
		Stack.Notes.Add(TEXT("a \"quoted\" note, (with) a comma"));
		Stack.Stats.Add(TEXT("Damage"), Amount * 2);
		Stack.Stats.Add(Item, Amount);
		Stack.Random = FRandomStream(Amount);
		// Moves the stream on, away from the seed it started with.
		Stack.Random.GetUnsignedInt();
		return Stack;
	}

	FESaveProofEntry MakeEntry(const int32 Value)
	{
		FESaveProofEntry Entry;
		Entry.Marked = Value;
		Entry.Unmarked = Value + 1;
		Entry.Inherited = Value + 2;
		return Entry;
	}
}

FESaveProofPouch::FESaveProofPouch()
{
	Ammo.Add(TEXT("Arrow"), 5);
}

UESaveProofValues::UESaveProofValues()
{
	Fixed[0] = 1;
	Fixed[1] = 2;
	Fixed[2] = 3;
	Found.Add(TEXT("Cave"));
	Ammo.Add(TEXT("Arrow"), 5);
}

void UESaveProofValues::Fill(const int32 Set)
{
	using namespace ESaveProofPrivate;
	const bool bFirst = Set == 1;

	// The first set has zeros and empty values where the defaults have none.
	bFlag = !bFirst;
	Byte = static_cast<uint8>(200 + Set);
	Kind = bFirst ? EESaveProofKind::None : EESaveProofKind::Potion;
	Number = bFirst ? 0 : -42;
	// More than a double can hold.
	Big = 9007199254740993LL + Set;
	Single = 0.1f * Set;
	Exact = Set / 3.0;
	Title = bFirst ? FString() : FString(TEXT("\u00C7ad\u0131r, \"camp\""));
	Id = bFirst ? FName() : FName(TEXT("Door_3"));
	Plain = FText::FromString(bFirst ? FString() : FString(TEXT("Kemal's camp")));
	Localized = bFirst ? LOCTEXT("OldMine", "The old mine") : LOCTEXT("NewMine", "The new mine");
	Formatted = FText::Format(LOCTEXT("Points", "{0} points"), FText::AsNumber(12 * Set));

	Place = FVector(0.1 * Set, -2.0e7, 1.0e-12);
	Facing = FRotator(10.1 * Set, 0.0, -45.0);
	Turn = Facing.Quaternion();
	Frame = FTransform(Turn, Place, FVector(1.0, 2.0, 3.0));
	Tint = FLinearColor(0.1f * Set, 0.f, 0.f, 0.5f);
	Paint = FColor(static_cast<uint8>(10 * Set), 0, 0, 0);
	Guid = FGuid(1, 2, 3, static_cast<uint32>(Set));
	Date = FDateTime(2026, 12, 29, 1, 2, 3, Set);
	Span = FTimespan::FromHours(1.5 * Set);
	Random = FRandomStream(Set);
	Random.GetUnsignedInt();

	Tags.Reset();
	Tags.AddTag(bFirst ? ESaveMessages::Saved.GetTag() : ESaveMessages::Loaded.GetTag());
	Path = FSoftObjectPath(FString::Printf(TEXT("/Game/Proof/Map%d.Map%d"), Set, Set));
	SoftObject = TSoftObjectPtr<UObject>(Path);
	SoftClass = bFirst ? UESaveProofItem::StaticClass() : UESaveProofScope::StaticClass();
	AnyClass = bFirst ? UESaveProofScope::StaticClass() : UESaveProofItem::StaticClass();

	Stack = MakeStack(TEXT("Potion"), Set * 7);
	FESaveProofLetter Letter;
	Letter.Text = bFirst ? TEXT("Come home.") : TEXT("Stay away!");
	Letter.Page = bFirst ? 0 : 2;
	Instanced = FInstancedStruct::Make(Letter);
	Fixed[0] = 0;
	Fixed[1] = Set * 10;
	Fixed[2] = Set * 20;

	Numbers.Reset();
	Stacks.Reset();
	Entries.Reset();
	EntriesByName.Reset();
	Found.Reset();
	Ammo.Reset();
	Slots.Reset();
	ByKind.Reset();
	for (int32 Index = 0; Index <= Set; ++Index)
	{
		const FName Key = *FString::Printf(TEXT("Set%d_Entry_%d"), Set, Index);
		Numbers.Add(Set * Index);
		Stacks.Add(MakeStack(Key, Set + Index));
		Entries.Add(MakeEntry(Set * 10 + Index));
		EntriesByName.Add(Key, MakeEntry(Set * 10 + Index));
		Found.Add(Key);
		Ammo.Add(Key, Index);
		Slots.Add(Key, MakeStack(Key, Set * 3 + Index));
	}
	ByKind.Add(bFirst ? EESaveProofKind::None : EESaveProofKind::Potion, 0.1f * Set);

	MarkedTransient = bFirst ? 0 : 9;
	Entry = MakeEntry(Set * 5);
	Pouch.Ammo.Reset();
	Pouch.Ammo.Add(TEXT("Bolt"), Set);
	Pouches = { Pouch };
	NotMarked = Set * 8;
}

UESaveProofItem::UESaveProofItem()
{
	Parts.Add(TEXT("Handle"), nullptr);
}

AESaveProofActor::AESaveProofActor()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Pouch = CreateDefaultSubobject<UESaveProofComponent>(TEXT("Pouch"));
	BuiltIn = CreateDefaultSubobject<UESaveProofItem>(TEXT("BuiltIn"));
}

void AESaveProofActor::FillValues(const int32 Number)
{
	Health = Number % 100;
	Title = FString::Printf(TEXT("Actor %d"), Number);
	Waypoint = FVector(Number * 0.1, Number, 0.0);
	Held = ESaveProofPrivate::MakeStack(TEXT("Torch"), Number % 10);
	Stats.Reset();
	Stats.Add(TEXT("Strength"), Number % 7);
	Stats.Add(TEXT("Speed"), Number % 11);
	Stats.Add(TEXT("Luck"), Number % 13);
}

void UESaveProofProgress::Fill()
{
	Money = 0;
	Unlocks = { TEXT("Bridge"), TEXT("SecretEnding") };
	Chests.Reset();
	Chests.Add(TEXT("Harbour"), ESaveProofPrivate::MakeStack(TEXT("Gold"), 12));
	Entry = ESaveProofPrivate::MakeEntry(20);
	Keepsake = NewObject<UESaveProofItem>(this);
	Keepsake->Item = TEXT("Ring");
	Keepsake->Charges = 0;
	Keepsake->NotMarked = 30;
	Cached = 40;
}

void UESaveProofOld::Fill()
{
	Health = 42;
	IntToFloat = 7;
	FloatToDouble = 0.5f;
	IntToBig = -3;
	NameToString = TEXT("Door_3");

	RemovedItem = NewObject<UESaveProofItem>(this);
	RemovedItem->Item = TEXT("Rope");
	RemovedItem->Charges = 1;
	KeptItem = RemovedItem;
	OtherType = RemovedItem;
	Removed = { TEXT("one"), TEXT("two") };

	const auto MakePack = [](const FName Item, const int32 Amount)
	{
		FESaveProofOldPack NewPack;
		NewPack.Item = Item;
		NewPack.Amount = Amount;
		NewPack.bLocked = true;
		return NewPack;
	};
	Pack = MakePack(TEXT("Nails"), 4);
	Packs = { MakePack(TEXT("Nails"), 5), MakePack(TEXT("Wood"), 6) };
	PacksByName.Reset();
	PacksByName.Add(TEXT("Shed"), MakePack(TEXT("Wood"), 8));
	Crate.Inside = MakePack(TEXT("Glass"), 9);
	Crate.Row = { MakePack(TEXT("Rope"), 10), MakePack(TEXT("Glass"), 11) };
	Crate.ByName.Reset();
	Crate.ByName.Add(TEXT("Top"), MakePack(TEXT("Straw"), 12));

	MarkedTransient = 3;
	SoftClass = UESaveProofOldScope::StaticClass();
	AnyClass = UESaveProofOldScope::StaticClass();
	UESaveProofOldScope* OldScope = NewObject<UESaveProofOldScope>(this);
	OldScope->Item = TEXT("Scope");
	OldScope->Zoom = 4.f;
	Scope = OldScope;
	Trap = NewObject<UESaveProofOldTrap>(this);

	Last = 99;
}

#undef LOCTEXT_NAMESPACE
