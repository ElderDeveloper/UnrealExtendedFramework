// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaMobileNative.h"

#if PLATFORM_IOS && EMETA_FACEBOOK
#include "IOS/IOSAppDelegate.h"
THIRD_PARTY_INCLUDES_START
#import <UIKit/UIKit.h>
#import <AuthenticationServices/AuthenticationServices.h>
#import <StoreKit/StoreKit.h>
#import <SafariServices/SafariServices.h>
#import <FBSDKCoreKit_Basics/FBSDKCoreKit_Basics.h>
#import <FBAEMKit/FBAEMKit-Swift.h>
#import <FBSDKCoreKit/FBSDKCoreKit.h>
#import <FBSDKCoreKit/FBSDKCoreKit-Swift.h>
#import <AppTrackingTransparency/AppTrackingTransparency.h>
#if EMETA_LOGIN
#import <CommonCrypto/CommonDigest.h>
#import <Security/Security.h>
#import <FBSDKLoginKit/FBSDKLoginKit.h>
#import <FBSDKLoginKit/FBSDKLoginKit-Swift.h>
#endif
#if EMETA_SHARE
#import <ImageIO/ImageIO.h>
#import <FBSDKShareKit/FBSDKShareKit.h>
#import <FBSDKShareKit/FBSDKShareKit-Swift.h>
#endif
THIRD_PARTY_INCLUDES_END

namespace EMetaMobile
{
    static NSString* AppleString(const FString& Value)
    {
        return [NSString stringWithUTF8String:TCHAR_TO_UTF8(*Value)];
    }
    static bool bInitialized = false; // Process SDK, main queue only.
    static int64 Showing = 0;
    static FDelegateHandle URLHandle;

    bool AppleTrackingPermitted()
    {
        return ATTrackingManager.trackingAuthorizationStatus == ATTrackingManagerAuthorizationStatusAuthorized;
    }

    static bool Prepare()
    {
        if (bInitialized) return true;
        NSBundle* Bundle = NSBundle.mainBundle;
        if (![[Bundle objectForInfoDictionaryKey:@"FacebookAppID"] isEqualToString:@EMETA_FB_APP_ID] ||
            ![[Bundle objectForInfoDictionaryKey:@"FacebookClientToken"] isEqualToString:@EMETA_FB_CLIENT_TOKEN]) return false;
        for (NSString* Key in @[@"FacebookAutoLogAppEventsEnabled", @"FacebookAdvertiserIDCollectionEnabled",
                                 @"FBSDKAutoLogMetaDataEnabled", @"FBSDKAutoLogProductImprovementEnabled"])
        {
            if (![[Bundle objectForInfoDictionaryKey:Key] isEqual:@(NO)]) return false;
            // Settings+PersistedProperties.swift reads saved booleans ahead of Info.plist.
            // A stale opt-in on upgrade must not open a collection window at initialization.
            id Saved = [NSUserDefaults.standardUserDefaults objectForKey:Key];
            if (Saved && ![Saved isEqual:@(NO)]) return false;
        }
        if (![[Bundle objectForInfoDictionaryKey:@"FBSDKAemAutoSetupEnabled"] isEqual:@(NO)]) return false;
        // SDK 19.1.0 configures dependencies synchronously here. Settings setters before this can
        // trigger the SDK's debug precondition. The delegate return value describes URL handling.
        [FBSDKApplicationDelegate.sharedInstance application:UIApplication.sharedApplication didFinishLaunchingWithOptions:nil];
        FBSDKSettings* Settings = FBSDKSettings.sharedSettings;
        Settings.isAutoLogAppEventsEnabled = NO;
        Settings.isAdvertiserIDCollectionEnabled = NO;
        Settings.isMetaDataCollectionEnabled = NO;
        Settings.isAutoLogProductImprovementEnabled = NO;
        if (Settings.isAutoLogAppEventsEnabled || Settings.isAdvertiserIDCollectionEnabled ||
            Settings.isMetaDataCollectionEnabled || Settings.isAutoLogProductImprovementEnabled) return false;
        bInitialized = true;
        return true;
    }

#if EMETA_LOGIN || EMETA_SHARE
    static UIViewController* Presenter()
    {
        for (UIScene* Scene in UIApplication.sharedApplication.connectedScenes)
        {
            if (Scene.activationState != UISceneActivationStateForegroundActive || ![Scene isKindOfClass:UIWindowScene.class]) continue;
            for (UIWindow* Window in ((UIWindowScene*)Scene).windows)
            {
                if (!Window.isKeyWindow) continue;
                UIViewController* Top = Window.rootViewController;
                while (Top.presentedViewController) Top = Top.presentedViewController;
                return Top;
            }
        }
        return nil;
    }

    static void OpenURL(UIApplication* App, NSURL* URL, NSString* Source, id Annotation)
    {
        if (![URL.scheme isEqualToString:[@"fb" stringByAppendingString:@EMETA_FB_APP_ID]]) return;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (bInitialized && Showing)
                [FBSDKApplicationDelegate.sharedInstance application:App openURL:URL sourceApplication:Source annotation:Annotation];
        });
    }
#endif

    void Attach()
    {
#if EMETA_LOGIN || EMETA_SHARE
        URLHandle = FIOSCoreDelegates::OnOpenURL.AddStatic(&OpenURL);
#endif
    }
    void Detach()
    {
#if EMETA_LOGIN || EMETA_SHARE
        FIOSCoreDelegates::OnOpenURL.Remove(URLHandle);
        URLHandle.Reset();
#endif
    }

#if EMETA_LOGIN
    static FBSDKLoginManager* LoginManager;

    static void Login(int64 Ticket, UIViewController* Controller, bool Classic, FString Raw)
    {
        if (Classic && !AppleTrackingPermitted())
        {
            Complete(Ticket, TEXT("TrackingDenied"));
            return;
        }
        // A trusted host may issue its own one-time challenge bound to a login attempt.
        if (Raw.IsEmpty())
        {
            uint8 Bytes[32];
            if (SecRandomCopyBytes(kSecRandomDefault, sizeof(Bytes), Bytes) != errSecSuccess)
            {
                Complete(Ticket, TEXT("NonceFailed"));
                return;
            }
            Raw = BytesToHex(Bytes, UE_ARRAY_COUNT(Bytes)).ToLower();
        }
        const FTCHARToUTF8 NonceBytes(*Raw);
        uint8 Digest[CC_SHA256_DIGEST_LENGTH];
        CC_SHA256(NonceBytes.Get(), static_cast<CC_LONG>(NonceBytes.Length()), Digest);
        const FString Hash = BytesToHex(Digest, UE_ARRAY_COUNT(Digest)).ToLower();
        FBSDKLoginConfiguration* Config = [[FBSDKLoginConfiguration alloc] initWithPermissions:@[@"public_profile"]
            tracking:(Classic ? FBSDKLoginTrackingEnabled : FBSDKLoginTrackingLimited) nonce:AppleString(Hash)];
        if (!Config) { Complete(Ticket, TEXT("InvalidConfiguration")); return; }
        Showing = Ticket;
        LoginManager = [[FBSDKLoginManager alloc] init];
        [LoginManager logInFromViewController:Controller configuration:Config completion:^(FBSDKLoginManagerLoginResult* Result, NSError* Error)
        {
            if (Showing != Ticket) return;
            Showing = 0;
            LoginManager = nil;
            if (Error || !Result) { Complete(Ticket, TEXT("LoginFailed")); return; }
            if (Result.isCancelled) { Complete(Ticket, TEXT("Cancelled")); return; }
            if (Classic && !AppleTrackingPermitted()) { Complete(Ticket, TEXT("TrackingDenied")); return; }
            if (Classic && Result.token && !Result.token.isExpired && !Result.token.isDataAccessExpired)
            {
                Complete(Ticket, {}, UTF8_TO_TCHAR(Result.token.tokenString.UTF8String));
            }
            else if (!Classic && Result.authenticationToken && [Result.authenticationToken.nonce isEqualToString:AppleString(Hash)])
            {
                // Only the trusted verifier should accept this credential after validating issuer, audience, expiry and nonce.
                Complete(Ticket, {}, {}, UTF8_TO_TCHAR(Result.authenticationToken.tokenString.UTF8String), Raw);
            }
            else Complete(Ticket, TEXT("InvalidCredential"));
        }];
    }
#endif
}

#if EMETA_SHARE
@interface EMPhoneShareDelegate : NSObject <FBSDKSharingDelegate>
@property(nonatomic) int64 ticket;
@property(nonatomic, strong) FBSDKShareDialog* dialog;
@end
static EMPhoneShareDelegate* ActiveShare;
@implementation EMPhoneShareDelegate
- (void)finish:(NSString*)error
{
    if (ActiveShare != self) return;
    EMetaMobile::Showing = 0;
    EMetaMobile::Complete(self.ticket, UTF8_TO_TCHAR(error.UTF8String));
    self.dialog = nil;
    ActiveShare = nil;
}
- (void)sharer:(id<FBSDKSharing>)sharer didCompleteWithResults:(NSDictionary<NSString*, id>*)results { [self finish:@""]; }
- (void)sharer:(id<FBSDKSharing>)sharer didFailWithError:(NSError*)error { [self finish:@"ShareFailed"]; }
- (void)sharerDidCancel:(id<FBSDKSharing>)sharer { [self finish:@"Cancelled"]; }
@end
#endif

namespace EMetaMobile
{
#if EMETA_SHARE
    static UIImage* DecodePhoto(const FString& Encoded)
    {
        if (Encoded.Len() > 1398104) return nil;
        NSData* Data = [[NSData alloc] initWithBase64EncodedString:AppleString(Encoded) options:0];
        if (!Data.length || Data.length > 1024 * 1024) return nil;
        NSDictionary* Options = @{(__bridge NSString*)kCGImageSourceShouldCache: @(NO)};
        CGImageSourceRef Source = CGImageSourceCreateWithData((__bridge CFDataRef)Data, (__bridge CFDictionaryRef)Options);
        if (!Source) return nil;
        UIImage* Image = nil;
        CFStringRef Type = CGImageSourceGetType(Source);
        if (Type && (CFEqual(Type, CFSTR("public.jpeg")) || CFEqual(Type, CFSTR("public.png"))) &&
            CGImageSourceGetCount(Source) == 1)
        {
            NSDictionary* Info = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(Source, 0, (__bridge CFDictionaryRef)Options));
            const uint64 Width = [Info[(__bridge NSString*)kCGImagePropertyPixelWidth] unsignedLongLongValue];
            const uint64 Height = [Info[(__bridge NSString*)kCGImagePropertyPixelHeight] unsignedLongLongValue];
            if (Width && Height && Width <= 2048 && Height <= 2048 && Width * Height <= 2097152)
            {
                NSDictionary* Decode = @{
                    (__bridge NSString*)kCGImageSourceCreateThumbnailFromImageAlways: @(YES),
                    (__bridge NSString*)kCGImageSourceCreateThumbnailWithTransform: @(YES),
                    (__bridge NSString*)kCGImageSourceThumbnailMaxPixelSize: @2048,
                    (__bridge NSString*)kCGImageSourceShouldAllowFloat: @(NO)
                };
                CGImageRef Pixels = CGImageSourceCreateThumbnailAtIndex(Source, 0, (__bridge CFDictionaryRef)Decode);
                if (Pixels)
                {
                    if (CGImageGetWidth(Pixels) * CGImageGetHeight(Pixels) <= 2097152) Image = [UIImage imageWithCGImage:Pixels];
                    CGImageRelease(Pixels);
                }
            }
        }
        CFRelease(Source);
        return Image;
    }
#endif

    static void RunOnMain(int64 Ticket, const FString& Op, const FEMetaArgs& Args, const FEMetaArgs& Parameters)
    {
        if (!IsLive(Ticket)) return;
        const bool ClassicLogin = Op == TEXT("Mobile.Login") && Args.FindRef(TEXT("Tracking")) == TEXT("Classic");
        if ((ClassicLogin || Args.Contains(TEXT("RequiresATT"))) && !AppleTrackingPermitted())
        {
            Complete(Ticket, TEXT("TrackingDenied"));
            return;
        }
        if (!Prepare()) { Complete(Ticket, TEXT("InvalidConfiguration")); return; }
        if (!IsLive(Ticket)) return;
        if (Op == TEXT("Mobile.Start")) { Complete(Ticket); return; }
#if EMETA_EVENTS
        if (Op == TEXT("Mobile.Flush")) { [FBSDKAppEvents.shared flush]; Complete(Ticket); return; }
        if (Op == TEXT("Mobile.Event") || Op == TEXT("Mobile.Purchase"))
        {
            NSMutableDictionary* Fields = [NSMutableDictionary dictionary];
            for (const auto& Pair : Parameters) Fields[AppleString(Pair.Key)] = AppleString(Pair.Value);
            if (!IsLive(Ticket)) return;
            if (Op == TEXT("Mobile.Purchase"))
                [FBSDKAppEvents.shared logPurchase:FCString::Atod(*Args.FindRef(TEXT("Amount")))
                    currency:AppleString(Args.FindRef(TEXT("Currency"))) parameters:Fields];
            else
                [FBSDKAppEvents.shared logEvent:AppleString(Args.FindRef(TEXT("Name"))) parameters:Fields];
            Complete(Ticket);
            return;
        }
#endif
        if (Showing) { Complete(Ticket, TEXT("Busy")); return; }
#if EMETA_LOGIN
        if (Op == TEXT("Mobile.Logout"))
        {
            [[[FBSDKLoginManager alloc] init] logOut];
            Complete(Ticket);
            return;
        }
        if (Op == TEXT("Mobile.Restore"))
        {
            FBSDKAccessToken* Token = FBSDKAccessToken.currentAccessToken;
            if (Token && !AppleTrackingPermitted()) Complete(Ticket, TEXT("TrackingDenied"));
            else if (Token && !Token.isExpired && !Token.isDataAccessExpired)
                Complete(Ticket, {}, UTF8_TO_TCHAR(Token.tokenString.UTF8String));
            else if (FBSDKAuthenticationToken.currentAuthenticationToken)
                Complete(Ticket, TEXT("FreshNonceRequired"));
            else Complete(Ticket, TEXT("NotSignedIn"));
            return;
        }
        if (Op == TEXT("Mobile.Login"))
        {
            UIViewController* Controller = Presenter();
            if (!Controller) { Complete(Ticket, TEXT("NoPresenter")); return; }
            Login(Ticket, Controller, Args.FindRef(TEXT("Tracking")) == TEXT("Classic"), Args.FindRef(TEXT("RawNonce")));
            return;
        }
#endif
#if EMETA_SHARE
        if (Op == TEXT("Mobile.Share") || Op == TEXT("Mobile.SharePhoto"))
        {
            UIViewController* Controller = Presenter();
            if (!Controller) { Complete(Ticket, TEXT("InvalidShare")); return; }
            id<FBSDKSharingContent> Content = nil;
            const bool Photo = Op == TEXT("Mobile.SharePhoto");
            if (Photo)
            {
                UIImage* Image = DecodePhoto(Args.FindChecked(TEXT("ImageBase64")));
                if (!Image) { Complete(Ticket, EFResultCodes::InvalidArgument); return; }
                FBSDKSharePhotoContent* Photos = [[FBSDKSharePhotoContent alloc] init];
                Photos.photos = @[[[FBSDKSharePhoto alloc] initWithImage:Image isUserGenerated:YES]];
                Content = Photos;
            }
            else
            {
                NSURL* Link = [NSURL URLWithString:AppleString(Args.FindRef(TEXT("Url")))];
                if (!Link.host.length || Link.user || Link.password || ![Link.scheme isEqualToString:@"https"])
                {
                    Complete(Ticket, TEXT("InvalidShare"));
                    return;
                }
                FBSDKShareLinkContent* LinkContent = [[FBSDKShareLinkContent alloc] init];
                LinkContent.contentURL = Link;
                Content = LinkContent;
            }
            if (!IsLive(Ticket)) return;
            Showing = Ticket;
            ActiveShare = [[EMPhoneShareDelegate alloc] init];
            ActiveShare.ticket = Ticket;
            ActiveShare.dialog = [[FBSDKShareDialog alloc] initWithViewController:Controller content:Content delegate:ActiveShare];
            if (Photo) ActiveShare.dialog.mode = FBSDKShareDialogModeNative;
            if (!ActiveShare.dialog.canShow || ![ActiveShare.dialog show]) [ActiveShare finish:@"NotAvailable"];
            return;
        }
#endif
        Complete(Ticket, EFResultCodes::NotAvailable);
    }

    bool Submit(int64 Ticket, const FString& Operation, const FEMetaArgs& Args, const FEMetaArgs& Parameters)
    {
        // A block captures references as references. Take owned copies before crossing threads.
        const FString OpCopy = Operation;
        const FEMetaArgs ArgsCopy = Args, ParamsCopy = Parameters;
        dispatch_async(dispatch_get_main_queue(), ^{ RunOnMain(Ticket, OpCopy, ArgsCopy, ParamsCopy); });
        return true;
    }
}
#endif
