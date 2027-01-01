// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveTypes.h"

class FNumericProperty;
class FProperty;
class UClass;
class UScriptStruct;
class UStruct;

/**
 * How the values of saved variables are kept, shared by the writer, the reader and the tools.
 *
 * The plugin goes through an object's variables itself instead of handing the object to Unreal's serializer.
 * A save then does not depend on what a version of Unreal, or a packaged game, does with marks, defaults and
 * renamed variables, and it can be read without the classes that made it.
 *
 * The values of one object are a row of entries, and a 0 at the end:
 *
 *     uint64 variable, int32 size, then the value
 *
 * FESaveNames of the save tells the name and the type of a variable. A struct's value is such a row again, for
 * its own variables. Every variable is written, also one that equals its default: the default may be another one
 * when the save is loaded. A variable that is gone, or whose type fits no longer, is passed over by its size.
 */

/**
 * The type of a saved value, as it stands in FESaveNames:
 *
 *     bool  i32  u8  f64  string  name  text  enum  object  path
 *     struct /Script/MyGame.Stack          the struct's variables
 *     native /Script/CoreUObject.Vector    what the struct's own Serialize writes
 *     instanced                            a struct that says itself which one it is
 *     list(i32)                            arrays, sets and fixed arrays
 *     map(name,list(string))
 *     exported                             text, as Unreal copies a value to the clipboard
 *     other OptionalProperty               what Unreal's property writes
 */
struct FESaveValueType
{
	enum class EKind : uint8
	{
		Unknown,
		Bool,
		/** Whole numbers of Size bytes. */
		Signed,
		Unsigned,
		Real,
		String,
		Name,
		Text,
		/** The value's name, or # and its number when it has none. */
		Enum,
		/** An actor, component, object or class; see EESaveReferenceKind. */
		Object,
		/** A soft reference. */
		Path,
		Struct,
		Native,
		Instanced,
		List,
		Map,
		Exported,
		Other
	};

	EKind Kind = EKind::Unknown;

	/** Bytes of a number. */
	int32 Size = 0;

	/** The struct, or for Other the class of the property. */
	FString Path;

	/** What a list holds; the key and the value of a map. */
	TArray<FESaveValueType> Inner;

	/** Unknown for a type of a later build. */
	static FESaveValueType Parse(const FString& Text);

	/** Every list element has at least a tag, a number, a length, or a variable terminator. */
	int32 MinBytes() const
	{
		if (IsNumber())
		{
			return Size;
		}
		switch (Kind)
		{
		case EKind::Bool:
		case EKind::Object:
		case EKind::Text:
			return 1;
		case EKind::Struct:
		case EKind::Instanced:
			return sizeof(uint64);
		default:
			return sizeof(int32);
		}
	}

	bool IsNumber() const { return Kind == EKind::Signed || Kind == EKind::Unsigned || Kind == EKind::Real; }

	/** A value that can become any other plain one: a number a text, a name an enum value, ... */
	bool IsPlain() const { return IsNumber() || Kind == EKind::Bool || Kind == EKind::String || Kind == EKind::Name || Kind == EKind::Text || Kind == EKind::Enum; }
};

/** What a saved reference to an object is made of. The numbers are in the files. */
enum class EESaveReferenceKind : uint8
{
	None = 0,
	/** A saved actor or object: its id. Without one, the actor or object the values belong to. */
	Saved = 1,
	/** A component: the id of its actor, as above, and its name. */
	Component = 2,
	/** An object that is saved together with the one the values belong to: its place in FESaveRecord::Inner. */
	Inner = 3,
	/** An asset, a class or a part of one: its path. */
	Path = 4,
	/** Something the game makes again by itself, such as a dynamic material. A load leaves the variable alone. */
	Kept = 5
};

/** One variable that is saved. */
struct FESaveVariable
{
	const FProperty* Property = nullptr;

	/**
	 * The name in the file. One made in Blueprint has its id behind it, "Health#0123456789ABCDEF...": the id
	 * stays when the variable gets another name.
	 */
	FString Name;

	FString Type;

	/** Stands for both in the values. */
	uint64 Number = 0;

	/** Deprecated in C++: read from older saves, and not written any more. */
	bool bReadOnly = false;
};

/**
 * Finds out which variables of a class or struct are saved, once for each.
 *
 * For one capture or load at a time: a Blueprint that is compiled gets new variables.
 */
class FESaveLayouts
{
public:
	/** Names: gets every variable that is asked for, for a capture; null for a load. */
	explicit FESaveLayouts(FESaveNames* InNames)
		: Names(InNames)
	{
	}

	/** bWhole takes everything that is not Transient. Otherwise only marked variables are saved. */
	const TArray<FESaveVariable>& Get(const UStruct* Struct, bool bWhole);

	/**
	 * Whether a struct in a marked variable is saved with all its variables. That is one without marks, and every
	 * struct of Unreal itself: a game cannot change the marks of those, and they may cover only some variables.
	 */
	bool IsTakenWhole(const UScriptStruct* Struct);

	/** Whether any variable of the class or struct is marked SaveGame, inherited ones included. */
	static bool HasMarks(const UStruct* Struct);

	static FString Describe(const FProperty* Property);
	static FString Describe(const UScriptStruct* Struct);

	/** What a saved variable is called in Struct today, or None when it cannot be found under another name. */
	static FName FindNewName(const UStruct* Struct, const FString& SavedName);

	/** The name without the id of a Blueprint variable. */
	static FString GetPlainName(const FString& SavedName);

private:
	FESaveNames* Names;
	TMap<const UStruct*, TUniquePtr<TArray<FESaveVariable>>> Marked;
	TMap<const UStruct*, TUniquePtr<TArray<FESaveVariable>>> Whole;
	TMap<const UScriptStruct*, bool> TakenWhole;
};

namespace ESaveValues
{
	/** Kind and size of a variable that is a number and not an enum value; Unknown for all others. Lists of these are written in one piece. */
	FESaveValueType GetNumberType(const FProperty* Property);

	bool IsSigned(const FNumericProperty* Property);

	/** A number, bool, enum value, string, name or text; see FESaveValueType::IsPlain. */
	bool IsPlain(const FProperty* Property);

	/** A reference that is written as what it points to: hard, weak, lazy and interface variables, and classes. */
	bool IsReference(const FProperty* Property);

	/** FSoftObjectPath or FSoftClassPath: written as a path, like a soft reference. */
	bool IsPathStruct(const UScriptStruct* Struct);

	bool IsInstancedStruct(const UScriptStruct* Struct);

	/** A class or struct that comes with the engine. */
	bool IsOfUnreal(const UStruct* Struct);

	/** A class of Unreal itself, or a Blueprint of one: dynamic materials, animation, widgets. */
	bool IsClassOfUnreal(const UClass* Class);
}
