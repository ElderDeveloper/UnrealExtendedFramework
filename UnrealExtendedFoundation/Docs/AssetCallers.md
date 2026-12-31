# Varlık yükleme çağrıları ve uyumluluk

[Birleşik sistem](UnifiedAssetSystem.md) · [API kullanımı](AssetManagement.md) · [Kaynak denetimi](../../Tests/PluginPlans/test_asset_callers.py)

Başlangıç noktası `3defe529`. Tablolar eklentilerin C++ çağrılarını ve yayımlanan Blueprint düğümlerini kapsar. Depodaki içerik dosyalarında bu düğümleri kullanan örnek bir Blueprint grafiği saptanmadı. Projelerin kendi grafiklerini ayrıca derleyin.

## Kimlikler ve ayarlar

| Sahip | API veya ayar | Korunan davranış |
|---|---|---|
| Foundation, GameInstance | [RequestAssets, CancelRequest, ReleaseLease, GetAssetSnapshot](../Source/ExtendedFoundation/Public/Assets/EFAssetLoadSubsystem.h) | Her kabul edilen istek, boş grupta bile sonraki oyun iş parçacığı turunda yanıtlanır. Geçersiz kimliğe geri çağrı gelmez. İptal bekleyen işi, lease bırakma teslim edilen grubu etkiler. |
| Foundation, Blueprint | [Load Asset Group, Get Loaded Asset](../Source/ExtendedFoundation/Public/Assets/EFAsyncLoadAssetGroup.h), Release Asset Lease | Zorunlu hata grubu başarısız kılar. İsteğe bağlı eksikler satırda görülür. Sonuçtaki zayıf nesne referansını kullanırken lease tutulur. |
| Foundation, çalışma zamanı | [ConfigureLoadLimits ve FEFAssetRequestOptions](../Source/ExtendedFoundation/Public/Assets/EFAssetLoadTypes.h) | Kuyruk, eşzamanlılık, öncelik, yaşlandırma ve tahmini bellek bütçesi oyun örneğine aittir. Sınırlar bekleyen iş yokken değiştirilir. Sıfır zaman aşımı süre sınırını kapatır. |
| Foundation, proje ayarları | [Extended Assets](../Source/ExtendedFoundation/Public/Assets/EFAssetSettings.h) içindeki `bEnableAssetMetrics` | Geliştirme sayaçları varsayılan olarak kapalıdır. Eski PerfSentinel tercihi bir kez taşınır. Ölçüm adları sahip, yol ve grup içermez. |
| Debug, oyun denemesi | [bCaptureAssetEvents ve SetAssetTraceEnabled](../../UnrealExtendedDebug/Source/ExtendedDebug/Public/EDbgPlaytest.h) | Yalnız izin verilen oyun örneği kayda girer. Süreç çağrıları bir PIE oturumuna atfedilmez. |
| Foundation, editör ve CI | [Hedef profili v1](../Scripts/tests/fixtures/profile.json), [Extended.AssetReport.1](../Scripts/ef_asset_report.py) | Profil platformu, yapılandırmayı, paketlemeyi, sıkıştırmayı, dağıtım kapsamını, motoru, ölçüm yöntemini, kökleri ve bütçeleri tanımlar. Örnek profil Win64 Development, IoStore ve Base+DLC kullanır. |
| SQL ve Meta, editör | [OnGatherSources](../Source/ExtendedFoundationEditor/Public/Assets/EFAssetAuditSources.h) | Dinamik kökler açıkça seçilen sağlayıcılardan gelir. Sağlayıcı eksiği olumsuz çıkarımı engeller. |

[Olay kaydında](../Source/ExtendedFoundation/Private/Assets/EFAssetDiagnostics.cpp) `buildId` paketlemeyi, `runId` koşuyu, `captureSessionId` kaydı, `processId` işletim sistemi sürecini, `session` oyun örneğini tanımlar. Aynı süreçte iki PIE örneği aynı `requestId` değerini üretebilir. İstek ve lease için oyun örneği GUID’siyle birlikte `requestId` veya `leaseId` kullanılır. Bu sayaçlar JSON’a ondalık metin olarak yazılır. `platformSeconds` süreç saatini, `captureElapsedSeconds` kaydın başlangıcından geçen süreyi saniye olarak gösterir. `durationMs` ve varsa `queueMs` milisaniyedir. Eksik kuyruk süresi sıfır sayılmaz. İz kimliği bilinmiyorsa otomatik birleştirme yapılmaz.

## Oyun örneği olan tüketiciler

Yeni sahipli iş [RequestAssets](../Source/ExtendedFoundation/Private/Assets/EFAssetLoadSubsystem.cpp) kullanır. Varsayılan kapsam World’dür. GameInstance kapsamı, sahibi geçerli kaldığı sürece harita geçişini aşabilir.

| Mevcut sahip ve giriş noktası | Foundation grubu | Korunan davranış |
|---|---|---|
| [Loading, BeginLoadingTransition ve OpenLoadingLevel](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingTransitions.cpp) | `Loading.Required` ve `Loading.Visuals`, GameInstance | `bUseTrackedAssetLoading` açıldığında zorunlu yollar Critical, görseller Background olur. Boş hazırlık kapısı hemen açılır. Aynı yol iki gruba eklenmez. Dedicated server yalnız zorunlu grubu hazırlar. |
| [Placement, BeginSession](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementSessionComponent.cpp) | `Placement.Preview` | `bTrackPreviewAssets` ve `PreviewTimeoutSeconds` bileşene aittir. Yeni seçim eski sonucu geçersiz kılar. Dünya kapanırken önizleme sessizce biter. Dedicated server önizleme başlatmaz. |
| [Montaj, Play Animation And Wait For Notify](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Animation/Montage/EGAsyncAction_PlayMontage.cpp) | `Gameplay.Montage` | Önceden doğrudan motor isteğiydi. Hazır montaj hemen oynar. Etiket varyantı bir kez seçilir. İptal edilen yükleme oynatmayı başlatamaz. Proxy montajı aldıktan sonra lease bırakılır. |
| [Satranç masası](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Minigames/Chess/Table/EGChessTableActor.cpp) | `Chess.Visuals` ve `Chess.Interaction` | İki doğrudan motor isteği ve yerel yedek yönetici kaldırıldı. Gruplar bağımsız iptal edilir ve EndPlay’de bırakılır. Dedicated server oturma animasyonlarını kullanabilir, görsel, ses, efekt ve arayüz ön yüklemesini atlar. |
| [SQL, Load SQL Asset ve Preload SQL Asset Column](../../UnrealExtendedSQL/Source/ExtendedSQL/Private/ESQLAssets.cpp) | `SQL.Fields`, GameInstance | Yalnız önbellekte bulunmayan benzersiz yollar gönderilir. Öncelik aktarılır. Satır sırası, NULL, ilk hata, tür kontrolü, kısmi başarı, pin, LRU, süre aşımı ve Release SQL Asset Scope korunur. Geçici lease bırakılmadan önce başarılı nesneler ayrı tutulur. Boş veya tamamen önbellekteki sonuç aynı çağrıda `Ticket=0` döndürür. |
| [Animation, Preload ve Bind](../../UnrealExtendedAnimation/Source/ExtendedAnimation/Private/EAnimSubsystem.cpp) | `Animation.Program` ve `Animation.Parts` | Hazır program hemen yanıtlanır. Programı tüketici tutar. Yeniden bağlama ve EndPlay eski parça isteğini iptal eder. |
| [Animation, FEAnimPagePool](../../UnrealExtendedAnimation/Source/ExtendedAnimation/Private/Motion/EAnimPages.cpp) | `Animation.Page` | Hazır sayfa hemen kopyalanır. Soğuk sayfa için kaynak baytı bildirilir. Sürüm, CRC, GPU yüklemesi, okur sayısı ve ayrı sayfa bütçesi havuzda kalır. |
| [Meta, MetaQuestUnlockFromCatalog ve MetaQuestSubmitCatalogScore](../../UnrealExtendedMeta/Source/ExtendedMeta/Private/EMetaCatalog.cpp) | `Meta.Quest.Catalog`, GameInstance | `UEFPlatformSettings.Catalog` türü doğrulanır. Hesap veya katalog değiştiğinde geç yanıt yazma başlatmaz. Aynı katalog için diğer kullanıcıların bağımsız talepleri korunur. |

## Uyumluluk çağrıları

[Preload](../Source/ExtendedFoundation/Private/Assets/EFAssetLoading.cpp) ve takipli istekler aynı motor yöneticisine gider. Eski API ham handle döndürür. Yalnız boş yollar varsa geri çağrı aynı çağrıda çalışır. Aşağıdaki tablo bu sözleşmeye bağımlı yerleri listeler. Parantezler birden fazla çağrı olan dosyalardaki sayıyı gösterir.

| Sahip ve kaynak | Foundation API’si | Gerekçe |
|---|---|---|
| Platform, `EFPlatformSubsystem.cpp` | Preload ve Resolve | Başlatmada katalog ısıtılır. GetCatalog eşzamanlıdır. |
| Loading, `EFLoadingScreenSubsystem.cpp`, `EFLoadingTransitions.cpp` (2) | Preload, TryResolve ve Resolve | Oyun açılışı ile geçişlerin ömürleri ayrıdır. Takip seçeneği kapalı projelerde mevcut hazırlık süresi korunur. Hızlı sunumda widget yalnız hazır font ve görselleri kullanır. |
| Havuz, `EFObjectPoolSubsystem.cpp` | Preload | BeginPlay sonrasında hazır sınıflar hemen, diğerleri geldikçe hazırlanır. Bekleme sırasında aktör doğrudan oluşturulabilir. |
| Altyazı, `EFSubtitleSubsystem.cpp` (3), `EFSubtitleAudioPlayer.cpp`, `EFSubtitleSettingsHelpers.cpp` | Preload ve Resolve | Varsayılan kaynaklar, veri tablosu, stil ve ses ömürleri ayrıdır. Ses politikası ham handle döndürür. `bPreloadVoiceSounds` korunur. |
| Yerelleştirme editörü, `EELocContextWidgets.cpp`, `EELocalizationContextProviders.cpp` | Preload | Önizleme ve bağlam sağlayıcısı GameInstance olmadan çalışır. |
| GAS, `EGASAbilitySystemComponent.cpp` ve Gameplay, `EGInteractionComponent.cpp` | Preload ve Resolve | Giriş eylemi bağlama sırasında hemen gereklidir. Bileşen ön yükleme handle’ını tutar. |
| Gameplay, `EGAnimationSet.cpp` | Preload ve Resolve | Veri varlığı bir dünyaya bağlı değildir. ResolveAnimation eşzamanlı kalır. |
| Gameplay, `EGSoftCollisionSubsystem.cpp` | Preload ve Resolve | Varsayılan profil dünya başlarken ısıtılır. Bileşen ilk kullanımda profili hemen alır. |
| Placement, `EGPlacementSessionComponent.cpp` | Preload | Takip kapalıyken hazır seçimler hemen başlar. |
| [Animation, EAnimAssetLoading.cpp](../../UnrealExtendedAnimation/Source/ExtendedAnimation/Private/EAnimAssetLoading.cpp) | Preload | GameInstance bulunmayan editör ve bağımsız havuzlar ile Foundation 1.9 öncesi sürümler. Reddedilmiş takipli iş yeniden gönderilmez. |
| SQL, `ESQLAssets.cpp` | Preload | Yalnız Foundation 1.3–1.8 için derlenir. SQL’in eski sürüm desteği korunur. |

## Eşzamanlı erişim ve doğrudan çağrılar

| Sahip | Hedef API | Gerekçe |
|---|---|---|
| Modular Settings, oyuncu, dünya ve yerel ayarlar | Resolve | Kapsayıcı, şablon ve ses profili ilk ayar işlemi için hemen gerekir. |
| EOS Voice ve Firebase Remote Config | Resolve | `VoiceSound` ve `DefaultValuesAsset` ilk kullanıma hazır olmalıdır. |
| Placement, sağlayıcı, biçim, taşıma ve yerleştirme | Resolve ve TryResolve | Sağlayıcı ilk sorgudan önce seçilir. Yerleştirme işlemi eşzamanlı kalır. Takipli önizleme yalnız hazır nesneleri kullanır. |
| Chess, EGChessEngineAssets | Resolve | Önceden yüklenemeyen içerik ve yerleşik yedek şekillerin eşzamanlı maliyeti geliştirme derlemelerinde görünür. |
| [Quest, EGQuestJsonParser](../../UnrealExtendedQuest/Source/UnrealExtendedQuest/IO/EGQuestJsonParser.cpp) | StaticLoadObject uyumluluğu | JSON içe aktarma, yansıtılan özelliğin dinamik sınıfını yükleme sırasında sınırlar ve sınıfın üst türünü doğrular. Bir oyun örneği gerekmez. |
| Editör doğrulaması, önizleme ve varlık açma | Editörün LoadSynchronous, TryLoad ve LoadObject çağrıları | Animation Studio, Atlassian, Firebase paneli, Foundation Inspector, yerelleştirme, log, geçiş ve kontrol doğrulaması, satranç stili, Placement biçim aracı ve SQL Workbench kullanıcı eylemiyle çalışır. Bu işlemler PIE isteklerine bağlanmaz. |

Depo kökünde `python3 -B Tests/PluginPlans/test_asset_callers.py` tek motor yükleme noktasını ve uyumluluk çağrılarını denetler. Unreal otomasyonunda `LoadingScreen.TrackedAssets`, `Placement.TrackedPreview`, `Assets.MontageCancellation`, `Assets.ChessContentGroups`, `Assets.TrackedFields`, `Motion.PageLifetimes` ve `Runtime.Catalog` senaryoları yaşam sürelerini sınar.
