// Copyright Moon Punch Games. All Rights Reserved.
// Standalone test fixture. These stand-ins are never part of an Unreal module.
#pragma once
#include <vector>
#include <set>
#include <string>
#include <map>
#include <memory>
#include <functional>
#include <cstring>
#include <cassert>
#include <cstdint>
#include <cctype>
#define EXTENDEDFOUNDATION_API
#define EXTENDEDMETA_API
#define UENUM(...)
#define USTRUCT(...)
#define GENERATED_BODY()
#define UPROPERTY(...)
#define DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(...)
#define TEXT(x) x
#define TCHAR_TO_UTF8(x) x
#define MoveTemp(x) std::move(x)
#define Forward std::forward
using int32 = int;
constexpr int32 INDEX_NONE = -1;
using int64 = long long;
using uint8 = unsigned char;
using TCHAR = char;
struct FDateTime
{
};
struct FGuid
{
    int v = 0;
    static FGuid NewGuid()
    {
        static int n = 0;
        return {++n};
    }
    bool IsValid() const
    {
        return v != 0;
    }
    void Invalidate()
    {
        v = 0;
    }
    auto operator<=>(const FGuid &) const = default;
};
struct FCString
{
    static int Strlen(const char *s)
    {
        return std::strlen(s);
    }
};
enum class ESearchCase
{
    IgnoreCase,
    CaseSensitive
};
struct FString : std::string
{
    using std::string::string;
    bool IsEmpty() const
    {
        return empty();
    }
    int Len() const
    {
        return size();
    }
    bool Equals(const FString &v, ESearchCase mode) const
    {
        if (mode == ESearchCase::CaseSensitive) return compare(v) == 0;
        if (size() != v.size()) return false;
        for (size_t i = 0; i < size(); ++i)
            if (std::tolower((unsigned char)at(i)) != std::tolower((unsigned char)v.at(i))) return false;
        return true;
    }
    bool IsNone() const { return empty() || Equals("None", ESearchCase::IgnoreCase); }
    FString ToString() const { return *this; }
    FString TrimStartAndEnd() const
    {
        const auto first = find_first_not_of(" \r\n\t");
        return first == npos ? FString() : FString(data()+first, find_last_not_of(" \r\n\t")-first+1);
    }
    const char *operator*() const
    {
        return data();
    }
    template <class... A> static FString Printf(const char *, A...)
    {
        return {};
    }
};
using FName = FString;
const FName NAME_None;
template <class T> using TFunction = std::function<T>;
template <class T> using TSharedRef = std::shared_ptr<T>;
template <class T> using TSharedPtr = std::shared_ptr<T>;
template <class T> struct TWeakObjectPtr
{
    T *ptr = nullptr;
    TWeakObjectPtr() = default;
    T *Get() const { return ptr; }
    TWeakObjectPtr(T *p) : ptr(p)
    {
    }
    bool IsValid() const
    {
        return ptr;
    }
    T *operator->() const
    {
        return ptr;
    }
};
template <class T> struct TArray : std::vector<T>
{
    using std::vector<T>::vector;
    int Num() const { return this->size(); }
    template<class P> const T* FindByPredicate(P p) const
    {
        for (const auto& v : *this) if (p(v)) return &v;
        return nullptr;
    }
    void Add(T v)
    {
        this->push_back(v);
    }
    bool IsEmpty() const
    {
        return this->empty();
    }
    const T &Last() const
    {
        return this->back();
    }
};
template <class T> struct TSet : std::set<T>
{
    void Add(T value)
    {
        this->insert(value);
    }
    bool Contains(T value) const
    {
        return this->count(value);
    }
    int Num() const
    {
        return this->size();
    }
    void Reset()
    {
        this->clear();
    }
};
template <class K, class V> struct TPair
{
    K Key;
    V Value;
};
template <class K, class V> struct TMap : std::map<K, V>
{
    using std::map<K, V>::map;
    bool Contains(const K& k) const { return this->count(k); }
    const V* Find(const K& k) const { return Contains(k) ? &this->at(k) : nullptr; }
    void Add(K k, V v)
    {
        (*this)[k] = std::move(v);
    }
    V FindRef(K k) const
    {
        return this->count(k) ? this->at(k) : V{};
    }
    bool RemoveAndCopyValue(K k, V &v)
    {
        auto it = this->find(k);
        if (it == this->end())
            return false;
        v = std::move(it->second);
        this->erase(it);
        return true;
    }
    int Num() const
    {
        return this->size();
    }
};
