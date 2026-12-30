# Yükleme geçişleri

[UEFLoadingScreenSubsystem](../Source/UnrealExtendedFramework/Systems/Loading/EFLoadingScreenSubsystem.h) her `GameInstance` için tek etkin geçiş ve son 16 tamamlanmış kaydı tutar. Kimlikler 1’den başlayarak artar. İki PIE istemcisinde aynı sayı iki bağımsız geçişi gösterebilir. Kimliği alan oyun örneğini de sakla.

## Blueprint ile ilk geçiş

Harita değiştiğinde de yaşayan bir `GameInstance` Blueprint’i kullan.

1. **Begin Loading Transition** düğümüne `/Game/Maps/L_Harbor` ver. İsteğe bağlı bir [yükleme profili](../Source/UnrealExtendedFramework/Systems/Loading/Data/EFLoadingTransition.h) seç. Dönen `TransitionId` değerini sakla. Sıfır, alt sistemin kapanmakta olduğunu veya bir dinleyicinin geçişi devraldığını gösterir.
2. **Request Transition Hold** ile aynı kimliğe `InventorySync` isteği ekle. Sıfırdan farklı tamsayı istek kimliğini envanter çağrısıyla birlikte sakla. Başarıyla bitmiş eski bir çağrının yeni isteği bırakmasını önlemek için her çağrının kendi kimliğini kullan.
3. **Wait for Loading Preparation** başarılı olunca tek oyuncuda **Open Level** çağır. Elle yönetilen akışta ilk karenin görünmesi için `Get Map Travel Delay` kadar bekleyebilirsin. Hazırlık başarısızsa geçişi başlatma. Otomatik tek oyunculu seçenek için ilk adımda **Open Loading Level** kullan. Bu seçenek tam paket adı ister, zorunlu varlıkları ve gösterim gecikmesini bekler, ardından `OpenLevel` çağırır. İkinci bir harita açma çağrısı yapma.
4. Envanter yanıtı gelince **Release Loading Screen Hold** çağır. Aynı kimliği yeniden bırakmak etkisizdir. Sunucunun yanıtı hiç gelmezse hazır olma süresi dolduğunda son engel kayda geçer.
5. **Wait for Loading Transition** ile sonucu al. Bu düğümü ilk adımdan hemen sonra bağımsız bir dalda da başlatabilirsin. `OnSuccess` ve `OnFailure` aynı `Result` ve `Transition` alanlarını verir. Önbellekteki sonuca bağlanan düğüm etkinleştiği anda yanıt alır. Bilinmeyen, sıfır veya geçmişten çıkarılmış kimlik `InvalidArgument` döndürür.

[İki bekleme düğümü](../Source/UnrealExtendedFramework/Systems/Loading/EFAsyncWaitLoadingTransition.cpp) kendi zaman sınırını etkinleşince başlatır. Sıfır bu sınırı kapatır. **Async Task → Cancel** yalnızca o dinleyiciyi ayırır. **Cancel Loading Transition** sahibi bilinen geçişin bekleyişini ve sunumunu bitirir. Motora devredilmiş harita değişimi devam eder. Yeniden deneme yeni kimlik alır.

## C++ ve durum kaydı

```cpp
#include "Systems/Loading/EFLoadingScreenSubsystem.h"

// GameInstance ve Profile oyun kodundan gelir.
UEFLoadingScreenSubsystem* Loading = GameInstance->GetSubsystem<UEFLoadingScreenSubsystem>();
const int64 Id = Loading->OpenLoadingLevel(TEXT("/Game/Maps/L_Harbor"), Profile);
const int32 Inventory = Loading->RequestTransitionHold(Id, TEXT("InventorySync"));
Loading->WaitForLoadingTransition(Id, [](const FEFResult& Result, const FEFLoadingTransition& Record)
{
    UE_LOG(LogTemp, Log, TEXT("Transition %lld %s"), Record.TransitionId, *Result.ToString());
});
// Envanter isteğinin tamamlanma işlevinde, o isteğin sakladığı kimlikle çağır.
// Loading->ReleaseLoadingScreenHold(Inventory);
```

`GetActiveLoadingTransition` anlık bir kopya verir. `FindLoadingTransition` etkin kaydı ve geçmişi arar. `OnLoadingPhaseChanged` aşamayı ve görünürlük değişimini, `OnLoadingTransitionFinished` tek kapanış sonucunu bildirir. C++ için aynı adların `Native` son ekli karşılıkları vardır. Çağrıya özel geri dönüş için `WaitForLoadingTransition` kullan. Son parametre `true` olursa yalnızca hazırlığı bekler. `CancelLoadingWait` bu işlevin döndürdüğü çağrı kimliğini kabul eder.

| Aşama | Oyunun okuyabileceği durum |
|---|---|
| `Preparing` | Zorunlu varlıklar henüz hazır olmayabilir. |
| `ReadyForTravel` | Hedef harita için hazırlık bitti. Elle akışta oyun geçişi başlatır. |
| `LoadingMap` | Harita değişimi motora devredildi. Başka bir oyun örneğinin olayı bu kaydı tamamlamaz. |
| `WaitingForHolds` | Aynı dünyadaki açık istekler bekleniyor. |
| `WaitingForWorld` | Aktör, istek, seviye akışı ve özel sorgular sırayla denetleniyor. |
| `Settling` | `bWorldReady` doğruyken `bScreenVisible` hâlâ doğru olabilir. Bu ek süreyi üst sınır keserse sonuç başarılıdır. |
| `Finished` | Denetim ve sunum temizlendi. Sonuç, zamanlar ve son engeller geçmişe yazıldı. |

`Blockers` son denetimdeki engelleri içerir. `RegisterReadinessQuery(Query, TEXT("Pool"))` ile kayıtlı sorguya ad verebilirsin. `Queries` satırlarında `NotEvaluated` önceki koşulun denetimi durdurduğunu veya sorgunun bağlı olmadığını gösterebilir. Tanı için sorgu yeniden çalıştırılmaz. Bir sorgu kendisinden sonraki bir kaydı kaldırırsa o işlev aynı turda da atlanır. Sorguları kısa ve yan etkisiz tut.

`ReadinessStartedAtSeconds` etkin zaman sınırının başlangıcını `FPlatformTime::Seconds` ile verir. Aynı haritadaki görünür istekte sayaç başlar. Harita yüklenirken sıfırlanır. Yüklemeden sonra hazır olma denetimi kurulunca o denetimin başlangıcını verir. Son kayıtta sıfırdan büyükse bekleme süresi `FinishedAtSeconds - ReadinessStartedAtSeconds` olarak ölçülebilir. Başka bir harita dinleyicisinin çağrılma sırası ölçümü etkilemez. İlk sorguda dünya hazırsa ek gösterim gecikmesi hemen başlar.

`WorldReadinessMaxWaitTime` hazırlık ve geçişin başlamasını, görünür istekleri ve yükleme sonrası hazır olmayı ayrı sürelerle sınırlar. Sıfır sınırı kaldırır. Haritanın engelleyici yükleme süresi bu hesaba girmez. İki PIE örneği arasında sahibi belirsiz bir hata olursa bekleme sürebilir. Sahibi bilen oyun kodu kimlikle iptal edebilir. Elle **Hide Loading Screen** eski davranışı korur ve istekleri saklar. Kimlikle iptal yalnızca ilgili geçişin isteklerini siler.

## Profil ve hızlı gösterim

- `RequiredAssets` girdileri doğrulanır ve tekilleştirilir. Boş girdi `InvalidArgument`, yüklenemeyen varlık `MissingRequiredAsset` üretir. `OptionalVisuals` özel widget fabrikası için önceden yüklenir. Eksik bir görsel geçişi engellemez.
- Boş `BackgroundImage`, `LoadingTipFont` ve boş katman listesi proje ayarlarını devralır. Dolu bir `MaterialLayers` listesi proje listesinin yerini alır. Materyal alanı `User Interface` olmalıdır. Editördeki profil denetimi, profilde tanımlı başvuruların yanında kullanılan proje ayarlarındaki arka plan, yazı tipi ve materyal başvurularını da kontrol eder.
- `bUseTrackedAssetLoading` varsayılan olarak kapalıdır. Açıldığında Foundation, `Loading.Required` ve `Loading.Visuals` isteklerini aynı `TransitionId` ile ayrı izler. Yalnızca üst düzey nesne yolları geçerlidir. Zorunlu grup kuyrukta görsellerden önce yer alır. Kuyruk kapasitesi ve yükleme tanıtıcısı sorunları `NotAvailable`, zaman aşımı `TimedOut` üretir. Zorunlu liste boşsa hazırlık aynı çağrıda tamamlanır. Diğer listelerde önbellek isabeti bile ertelenir. Ayrılmış sunucuda görsel isteği açılmaz.
- İzlenen yükleme hızlı gösterimi de etkinleştirir. İstekler ve yüklenen kaynaklar `GameInstance` kapsamında harita değişimini aşar. Geçiş sona erdiğinde bekleyen istekler iptal edilir ve geçişin kaynakları serbest bırakılır. Proje ayarlarının başlangıç yüklemesi bağımsızdır.
- `bFastPresentation` açıkken hazır kaynaklar kullanılır. Varsayılan Slate ve MoviePlayer yüzeyleri eşzamanlı yükleme, derleme ve doku akışı beklemesini atlar. Eksik görselde düz renk ve varsayılan yazı tipi kullanılır. Yüklenmeyen materyalin dizini korunur.
- `bReduceMotion` animasyonlu katmanları ve dönen göstergeyi gizler. `bHighContrast` siyah zemin ve beyaz metin kullanır. Uzun çeviriler satırlara bölünür ve gerektiğinde küçültülür. Sayısal ilerleme bilinmediğinde yerelleştirilebilir aşama adı gösterilir.
- [Slate bileşeni](../Source/UnrealExtendedFramework/Systems/Loading/Widget/SEFLoadingScreenWidget.cpp) kullanılan dokuyu, yazı tipini ve materyalleri güçlü referanslarla tutar. MoviePlayer kopyası çizim sırasında alt sistemi sorgulamaz. `SetWidgetFactory` kullanan oyun kendi bileşeninin kaynak ömründen ve iş parçacığı güvenliğinden sorumludur. Fabrika kendi kaydını değiştirebilir. İç içe bir oluşturma çağrısı varsayılan Slate görünümünü kullanır. Yeni bir geçiş başlamışsa eski fabrikanın döndürdüğü görünüm eklenmez.

## Harita ve seviye türleri

| Deneme | Uygulama ve kabul |
|---|---|
| Alt seviye | `BeginLoadingTransition(NAME_None)` sonrasında hemen bir istek aç. Oyunun seviye yükleme çağrısı tamamlanınca bırak. Görünür olması gereken seviye henüz gizliyse dünya bekleyişi sürer. |
| World Partition | Oyunun akış kaynağını etkinleştir ve isteği bırak. `bWaitForWorldPartitionBeforeHiding` açıkken akış tamamlanana kadar ekran sürer. Kapalıyken özel sorgu ve istekler yine çalışır. |
| Kesintisiz sunucu geçişi | Sunucu seyahati yönetir. Her istemci kendi hedefiyle `BeginLoadingTransition` çağırır. Standart harita olayları gelmediyse hedef dünyada `CompleteLoadingTravel(Id)` çağır. Dünya adı veya kimlik eşleşmezse ya da aynı geçişin varış bildirimi zaten işleniyorsa çağrı reddedilir. |
| İki PIE istemcisi | İlkinde bağlantı hatası üret. İkinci istemcideki istek, görünürlük ve kimlik korunmalı. Sonraki sahipsiz boş harita olayı diğer istemciyi kapatmamalı. |

Günlükte `Log LogEFLoadingScreen Verbose` ile harita olaylarını ve elle devri izle. `PreparationSeconds` zorunlu kaynakların hazır olma süresini, `PresentationSeconds` görselleri seçme ve hazırlama süresini, `WidgetCreationSeconds` iki yüzeyin toplam kurulum süresini, `MapLoadingSeconds` eşleşen motor olayları arasındaki süreyi verir. Ölçümler örtüşebilir. Otomatik seyahat sırasında yetkiyi veya envanter cevabını bu sayaçlardan çıkarsama.

## Doğrulama

Editörde `Automation RunTests UnrealExtendedFramework.LoadingScreen` çalıştır. [İstek ve hata testleri](../Source/UnrealExtendedFramework/Tests/EFLoadingScreenTests.cpp), [geçiş yaşam döngüsü](../Source/UnrealExtendedFramework/Tests/EFLoadingTransitionTests.cpp), [profil ve Blueprint beklemeleri](../Source/UnrealExtendedFramework/Tests/EFLoadingAsyncTests.cpp) ayrı senaryolardır. Paketlemeden önce `UnrealEditor-Cmd Project.uproject -run=EFValidateTransitions -RequireProfiles -unattended -nop4` ile profil referanslarını denetleyebilirsin.

[PlanTrial sonuçları](../../Tests/PluginPlans/Verification.md) UE 5.6.1 ve 5.8.4 editör testlerini, bağımsız oyunu ve Win64 Development paketlerini kapsıyor. [Dört envanter senaryosu](../../UnrealExtendedDebug/Docs/Inspection.md#inventorysync-entegrasyonu) gerçek viewport üzerinde erken bırakma, duraklatma, menü ve harita geçişini doğruladı.

Kendi oyununda şu kontrolleri ayrıca yap.

- **Bekleme süresi.** Bir saniyelik sınırla ilk isteği aç. 0,6 saniyede ikinci isteği ekle, ilkini bırak ve ekranı tekrar göster. Süre uzamamalı. Elle gizleyip yeniden gösterdiğinde ise yeni süre başlar. Son bırakma ve zaman aşımı aynı kareye denk gelirse her iki olay sırasını da dene. Yalnızca bir kapanış bildirimi gelmeli.
- **Dünya ve oyuncu.** Yukarıdaki geçiş türlerini tek ve çift PIE ile dene. Adanmış sunucuda istek kaydedilmeli, görsel hazırlık başlamamalı. Gerçek Blueprint pinlerini ve [iki oyuncunun odağını](PlayerPresentation.md#paketleme-öncesi-kontrol) kontrol et.
- **Görüntü.** MoviePlayer kapalıyken viewport üzerinden kapanışı, açıkken elle durdurmayı ve otomatik tamamlamayı ayrı dene. Harita değişiminde çöp toplandıktan sonra görseller kullanılabilir kalmalı. UE 5.6'da ışın izleme geometrisinin aynı karede iki kez güncellenmesini önlemek için `bAllowEngineTickDuringMoviePlayerLoadingScreen` kapalı kalsın. İlk görünür kare, harita yükü ve hazır olma süresini soğuk ve sıcak önbellekte ayrı ölç.
