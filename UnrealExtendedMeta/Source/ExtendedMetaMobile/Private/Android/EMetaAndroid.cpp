// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaMobileNative.h"

#if PLATFORM_ANDROID && EMETA_FACEBOOK
#include "Android/AndroidApplication.h"
#include "Android/AndroidJNI.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace EMetaMobile
{
    void Attach() {}
    void Detach() {}

    void CancelQueuedAndroid(int64 Ticket)
    {
        JNIEnv* Env = FAndroidApplication::GetJavaEnv();
        if (!Env || Env->PushLocalFrame(4) != JNI_OK) return;
        jclass Bridge = FAndroidApplication::FindJavaClass("com/moonpunch/extendedmeta/MetaMobile");
        jmethodID Method = Bridge ? Env->GetStaticMethodID(Bridge, "cancel", "(J)V") : nullptr;
        if (Method) Env->CallStaticVoidMethod(Bridge, Method, static_cast<jlong>(Ticket));
        if (Env->ExceptionCheck()) Env->ExceptionClear();
        Env->PopLocalFrame(nullptr);
    }

    static jstring ToJava(JNIEnv* Env, const FString& Value)
    {
        FTCHARToUTF16 Text(*Value);
        return Env->NewString(reinterpret_cast<const jchar*>(Text.Get()), Text.Length());
    }

    static FString FromJava(JNIEnv* Env, jstring Text)
    {
        if (!Text) return {};
        const jchar* Chars = Env->GetStringChars(Text, nullptr);
        if (!Chars) return {};
        FUTF16ToTCHAR Value(reinterpret_cast<const UTF16CHAR*>(Chars), Env->GetStringLength(Text));
        FString Copy(Value.Length(), Value.Get());
        Env->ReleaseStringChars(Text, Chars);
        return Copy;
    }

    bool Submit(int64 Ticket, const FString& Op, const FEMetaArgs& Args, const FEMetaArgs& Parameters)
    {
        JNIEnv* Env = FAndroidApplication::GetJavaEnv();
        if (!Env || !FJavaWrapper::GameActivityThis || Env->PushLocalFrame(12) != JNI_OK) return false;
        jclass Bridge = FAndroidApplication::FindJavaClass("com/moonpunch/extendedmeta/MetaMobile");
        jmethodID Method = Bridge ? Env->GetStaticMethodID(Bridge, "submit",
            "(Landroid/app/Activity;JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V") : nullptr;
        if (Method)
        {
            TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
            for (const TCHAR* Name : {TEXT("Name"), TEXT("Currency"), TEXT("Amount"), TEXT("Url")})
                if (const FString* Value = Args.Find(Name)) Body->SetStringField(Name, *Value);
            if (Op == TEXT("Mobile.SharePhoto"))
                Body->SetStringField(TEXT("ImageBase64"), Args.FindChecked(TEXT("ImageBase64")));
            TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
            for (const auto& Pair : Parameters) Params->SetStringField(Pair.Key, Pair.Value);
            Body->SetObjectField(TEXT("Params"), Params);
            FString Json;
            FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Json));
            Env->CallStaticVoidMethod(Bridge, Method, FJavaWrapper::GameActivityThis, static_cast<jlong>(Ticket),
                ToJava(Env, Op), ToJava(Env, Json), Env->NewStringUTF(EMETA_FB_APP_ID), Env->NewStringUTF(EMETA_FB_CLIENT_TOKEN));
        }
        const bool bOk = Method && !Env->ExceptionCheck();
        if (Env->ExceptionCheck()) Env->ExceptionClear(); // Do not log potentially sensitive exception strings.
        Env->PopLocalFrame(nullptr);
        return bOk;
    }
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_moonpunch_extendedmeta_MetaMobile_active(JNIEnv*, jclass, jlong Ticket)
{
    return EMetaMobile::IsLive(Ticket) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL Java_com_moonpunch_extendedmeta_MetaMobile_result(JNIEnv* Env, jclass, jlong Ticket, jstring Error, jstring Token)
{
    EMetaMobile::Complete(Ticket, EMetaMobile::FromJava(Env, Error), EMetaMobile::FromJava(Env, Token));
}
#endif
