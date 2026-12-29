// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Misc/EngineVersion.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/ObjectKey.h"
#include "UObject/ObjectVersion.h"

class FProperty;

/**
 * A first version of the writer that save objects and marked variables will share, step 1 of
 * Docs/DevelopmentPlan.md. It has every part the plan describes, so that the proof tests the real design
 * and not a sketch of it. Step 2 turns it into the plugin's writer.
 */

/**
 * Ways to take marked variables and whole structs, and still have Unreal follow variables that were renamed.
 *
 * Unreal's save-game flag does two things. It makes Unreal follow renames in a packaged game, which has no
 * other reason to look for them, and it makes Unreal skip every variable without a mark. Fields of structs
 * seldom have one, and a game cannot give one to Unreal's own structs. The proof finds out which way gets
 * the first without the second.
 */
enum class EESaveProofFilter : uint8
{
	/** The flag stays off and the archive decides alone. */
	Own,
	/** The flag is on and decides alone. Only here to compare with. */
	Unreal,
	/** The flag is on, except between Unreal's question about a variable the archive takes and that variable's value. */
	Switched,
	/** The flag is on, and the fields of structs that are saved whole are marked for as long as the archive lives. */
	Marked
};

struct FESaveProofRules
{
	EESaveProofFilter Filter = EESaveProofFilter::Switched;

	/** For save objects: everything is taken, marked or not, except what is Transient. */
	bool bWhole = false;

	// The proof turns these off one at a time, to see what Unreal does without them.

	/** Writes values that are zero as well. */
	bool bWriteZeros = true;

	/** Empties a map or set before its saved entries come in. */
	bool bEmptyFirst = true;

	/** Takes a marked variable although it is Transient. */
	bool bTakeTransient = true;

	/** Tells Unreal which variable it is at. */
	bool bKnowPlace = true;
};

/** What the archive has to ask about objects and structs. In the plugin the save subsystem answers. */
class FESaveProofContext
{
public:
	void Add(UObject& Object, FName Id);

	/** None when the object has no id. */
	FName FindId(const UObject* Object) const;
	UObject* FindObject(FName Id) const;

	/**
	 * Whether a struct is saved with all its fields. That is one without marks, and every struct of Unreal
	 * itself: a game cannot change the marks of those, and they may cover only some of the fields.
	 */
	bool IsTakenWhole(const UStruct* Struct);

	/** What saved variables pointed to that no load could find again. Saved as none. */
	TArray<FString> Lost;

private:
	/** Whether any field of Struct is marked, inherited ones included. */
	bool HasMarks(const UStruct* Struct);

	TMap<FName, TWeakObjectPtr<UObject>> Objects;
	TMap<FObjectKey, FName> Ids;
	TMap<const UStruct*, bool> MarkedStructs;
};

/** Which Unreal wrote some bytes. Reading them takes the same knowledge, and one file may hold bytes of several. */
struct FESaveProofOrigin
{
	FPackageFileVersion Package;
	FEngineVersion Engine;
	FCustomVersionContainer Custom;

	static FESaveProofOrigin Current();
	void Serialize(FArchive& Ar);
	void ApplyTo(FArchive& Reader) const;
};

/** Marks the fields of structs that are saved whole, and takes those marks away again. */
class FESaveProofMarks
{
public:
	FESaveProofMarks() = default;
	~FESaveProofMarks();
	FESaveProofMarks(const FESaveProofMarks&) = delete;
	FESaveProofMarks& operator=(const FESaveProofMarks&) = delete;

	/** Struct and every struct it can hold. */
	void Visit(const UStruct* Struct, bool bWhole, FESaveProofContext& Context);

private:
	void VisitValue(const FProperty* Property, bool bWhole, FESaveProofContext& Context);

	TSet<const UStruct*> Seen;
	TArray<FProperty*> Added;
};

/**
 * Writes the saved variables of an object in Unreal's own binary format, and reads them back.
 *
 * - Every saved value is written, also one that equals its default: it may have another value when the save
 *   is loaded.
 * - An object is written as what it is: a saved actor or object as its id, a component as its actor and its
 *   name, an asset or class as its path, and an object that lives inside a saved one with its own variables.
 */
class FESaveProofArchive : public FObjectAndNameAsStringProxyArchive
{
public:
	FESaveProofArchive(FArchive& InInnerArchive, const FESaveProofRules& InRules, FESaveProofContext& InContext);

	/** Writes or reads the saved variables of Object. */
	void SerializeValues(UObject& Object);

	virtual void Serialize(void* Data, int64 Size) override;
	using FObjectAndNameAsStringProxyArchive::operator<<;
	virtual FArchive& operator<<(FName& Value) override;
	virtual FArchive& operator<<(UObject*& Object) override;
	virtual FArchive& operator<<(FObjectPtr& Object) override;
	virtual FArchive& operator<<(FWeakObjectPtr& Object) override;

	virtual bool ShouldSkipProperty(const FProperty* InProperty) const override;
	virtual void PushSerializedProperty(FProperty* InProperty, const bool bIsEditorOnlyProperty) override;
	virtual void PopSerializedProperty(FProperty* InProperty, const bool bIsEditorOnlyProperty) override;

private:
	/** Whether Property is saved. In is the struct it is used in, which may be a child of the one that declares it. */
	bool Takes(const FProperty* Property, const UStruct* In) const;

	/** Turns Unreal's own filters off until the archive is used again, for a variable it takes. */
	void OpenGate(const FProperty* Property);
	void CloseGate();

	void WriteReference(UObject* Object);
	UObject* ReadReference();

	void WriteInner(UObject& Object);
	/** Reads the object whose record starts here. */
	UObject* ReadInner();
	UObject* MakeInner(UClass* Class, FName Name) const;
	bool LivesInSavedObject(const UObject& Object) const;

	/** Unreal adds the entries of a saved map or set to the ones that are there. */
	void EmptyMapsAndSets(const FProperty* Property, void* Value) const;

	FESaveProofRules Rules;
	FESaveProofContext& Context;
	FESaveProofMarks Marks;

	/** The object being written or read, and the ones it lives in. */
	TArray<UObject*> Open;
	/** The type of every variable being written or read, from the outside in; null when it is not a struct. */
	TArray<const UStruct*> OpenStructs;
	/** The variable of the innermost object whose maps and sets were emptied last. */
	const FProperty* Emptied = nullptr;

	bool bGateOpen = false;

	/** Objects inside the saved one, and the place of their record. */
	TMap<const UObject*, int64> WrittenObjects;
	TMap<int64, UObject*> ReadObjects;
};

namespace ESaveProof
{
	/** The saved variables of Object, behind the version of Unreal that wrote them. */
	TArray<uint8> Write(UObject& Object, const FESaveProofRules& Rules, FESaveProofContext& Context);

	/** False when the bytes are damaged or not all of them were read. */
	bool Read(UObject& Object, const TArray<uint8>& Bytes, const FESaveProofRules& Rules, FESaveProofContext& Context);
}
