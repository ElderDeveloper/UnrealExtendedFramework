# Foundation 1.9 · Varlık yönetimi

Bir önizleme kapandığında yüklemeyi iptal etmek veya aynı simgeyi kullanan iki panelden yalnız birinin referansını bırakmak için **takipli yükleme** kullan. Bu API mevcut `ExtendedFoundation` modülünde. Yeni bir proje Asset Manager sınıfı, SQL bağlantısı veya eklenti gerektirmez.

| İhtiyaç | Giriş noktası |
|---|---|
| Disk erişimi olmadan nesneye veya sınıfa bakmak | [`EFAssets::TryResolve`](../Source/ExtendedFoundation/Public/Assets/EFAssetLoading.h) |
| Bir handle ile önceden yüklemek, oyun örneği olmadan çalışmak | `EFAssets::Preload`. Boş liste veya yalnız boş yollar aynı çağrıda tamamlanır. |
| Hazır olmayan nesne için senkron yüklemeyi kabul etmek | `EFAssets::Resolve`. Geliştirme derlemesinde gerçek geri dönüşler ölçülür. |
| Tür, zorunluluk, süre sınırı, iptal veya kullanım ömrü izlemek | [`UEFAssetLoadSubsystem`](../Source/ExtendedFoundation/Public/Assets/EFAssetLoadSubsystem.h) veya **Load Asset Group** |
| İçerik ilişkilerini ve açık kullanımları incelemek | **Extended Framework → Foundation → Asset Inspector** |

## Bir grubun yaşam döngüsü

Blueprint’te **Load Asset Group** düğümüne paneli `Owner` olarak ver. Her satırda yol ve beklenen sınıfı seç. Bir Blueprint sınıfı için `bClassReference` açık olmalı ve yol üretilen sınıfa (`_C`) gitmeli. **On Success** çıkışında `Batch.Lease` değerini panelde sakla. `Items` dizisindeki geçerli satırları **Get Loaded Asset** ile oku. **On Failure** çıkışında grup hata koduna ve tekil satırlara bak.

Panel kapanırken bekleyen iş için **Async Task → Cancel**, teslim alınmış grup için oyun örneğinin Asset Load Subsystem’i üzerinden **Release Asset Lease** çağır. Düğüm imha edildiğinde ve dünya kapanırken Blueprint pinleri çalıştırılmaz. Geçerli sahibi olan açık bir iptal bir kez `Cancelled` verir.

### C++ örneği

Aşağıdaki örnekte bileşen aynı anda tek simge gösterir. `Ticket` ve `IconLease` bileşenin geçici alanlarıdır. `ClearIcon` görselin kendi referansını da kaldırır. Başta ve kapanışta aynı temizliği yap.

```cpp
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/Texture2D.h"
#include "Subsystems/EFSubsystems.h"

void UItemPanel::CloseIcon()
{
    ClearIcon();
    if (auto* Loader = Service.Get())
    {
        Loader->CancelRequest(Ticket);
        Loader->ReleaseLease(IconLease);
    }
    Ticket = {};
    IconLease = {};
    Service.Reset();
}

void UItemPanel::ShowIcon(const TSoftObjectPtr<UTexture2D>& Icon)
{
    CloseIcon();
    Service = EF::GetGameInstanceSubsystem<UEFAssetLoadSubsystem>(this);
    if (!Service.IsValid()) return;

    FEFAssetItem Item;
    Item.Path = Icon.ToSoftObjectPath();
    Item.ExpectedClass = UTexture2D::StaticClass();
    FEFAssetRequestOptions Options;
    Options.Group = TEXT("UI.ItemIcon");
    Ticket = Service->RequestAssets(this, { Item }, Options,
        [Weak = TWeakObjectPtr<UItemPanel>(this), Loader = Service](const FEFAssetBatchResult& Batch)
        {
            auto* Panel = Weak.Get();
            if (!Panel || Panel->Ticket != Batch.RequestId)
            {
                if (Loader.IsValid()) Loader->ReleaseLease(Batch.Lease);
                return;
            }
            Panel->Ticket = {};
            if (!Batch.Result.IsSuccess()) return;
            Panel->IconLease = Batch.Lease;
            Panel->SetIcon(Cast<UTexture2D>(Batch.Items[0].Object.Get()));
        });
}
```

`Service` alanının tipi `TWeakObjectPtr<UEFAssetLoadSubsystem>`, diğer iki alanın tipleri `FEFAssetRequestId` ve `FEFAssetLease`. Bu örnekte `UItemPanel`, `SetIcon` ve `ClearIcon` projeye ait.

- Tüm çağrılar oyun iş parçacığında yapılır. Geçersiz sahip, oyun örneği veya seçenek geçersiz kimlik döndürür. Reddedilen C++ isteği için geri çağrı yapılmaz. Kabul edilen boş grup ve hazır nesneler bile sonraki turda teslim edilir.
- Aynı gruptaki yinelenen yollar yükleme öncesi birleştirilir. Sonuçlar giriş sırasını korur ve her satır kendi tür denetiminden geçer. Boş isteğe bağlı satır `bUnset` olur. Zorunlu hata grubun ilk hata kodunu belirler. Kısmi başarısızlıkta lease verilmez. Geçerli nesnesi olmayan başarılı bir grubun da lease’i yoktur.
- Yanlış tür `TypeMismatch`, geçersiz üst düzey yol `InvalidArgument`, çözülemeyen varlık `NotFound`, handle oluşturulamaması halinde hâlâ çözülemeyen yol `NotAvailable` verir. Takipli yükleyici senkron yeniden deneme yapmaz.
- `TimeoutSeconds` kabulden teslimata kadar geçen gerçek süredir. Sıfır süre sınırını kapatır. İptal, süre dolması ve geç motor bildirimi ikinci sonuç üretemez. Sahip kaybolduğunda yalnız isteğe bağlı yerel `OnAbandoned` temizliği çalışır.
- `World` varsayılandır. `GameInstance` aynı oyun örneğinde yaşayan sahip için harita geçişine dayanır. Kimlikler başka bir PIE örneğinde geçmez. Kopya lease bağımsız bir kullanım hakkı vermez. SQL kapsamı, pin ve LRU sırası ayrı yönetilir.

## Pilotları ayrı ayrı açma

| Tüketici | Ayar | Kabul kontrolü |
|---|---|---|
| [Placement](../../UnrealExtendedGameplay/Docs/Placement.md) | Session Component üzerindeki `bTrackPreviewAssets` | A → B → kapat döngüsünde yalnız B görüntülenir. Eksik isteğe bağlı materyal senkron çağrı üretmez. Dünya değişince eski önizleme kapanır. |
| [Loading](../../UnrealExtendedFramework/Docs/LoadingTransitions.md) | Transition Profile üzerindeki `bUseTrackedAssetLoading` | `Loading.Required` hazır olmayı belirler. `Loading.Visuals` ayrı yüklenir. Zorunlu grup boşsa hazırlık anında biter. Sunucuda görsel iş başlamaz. |

İki ayar da başlangıçta kapalıdır. Birini kapattığında sonraki seçim veya geçiş önceki yolu kullanır. Etkin işin sahiplik kuralı değişmez.

## İzleme ve karşılaştırma

`Extended.Status` her oyun örneği için bekleyen istekleri, en eski beklemeyi, zaman aşımlarını, kuyruk ve lease sayılarını, benzersiz yolları ve tahminleri verir. `Assets.Process` oyun iş parçacığındaki senkron denemeleri toplar. Günlüğe aynı yol bir kez yazılsa da süre ve sayaç her denemede güncellenir.

Asset Inspector’da **Requests**, **Live leases** ve **Sync loads** sekmelerinden birini seç. Oturum ve metin filtresiyle grubu bul. Ayrıntılarda istek, geçiş, varsa koşu ve adım, türler, sonuç kodu ve süreler bulunur. Varlık açma ve bağımlılık taraması açık kullanıcı eylemi gerektirir. Süreç düzeyindeki eski çağrılara tahmini sahip atanmaz.

- Geçmiş en fazla 2.048 olay ve toplam 8.192 satır tutar. Tek olayda 64 satırdan sonrası `omittedItems` ile sayılır. Canlı durum alt sistemden okunur. Duraklatma gözlemciyi ayırır. **Export** için yerel JSON sınırı 16 MiB. Oturumdaki diğer referanslar yüzünden sıfır lease, belleğin boşaldığını kanıtlamaz.
- [Debug](../../UnrealExtendedDebug/Docs/Playtests.md) koşusunda `--asset-trace` veya `-EDbgAssetTrace` ile aynı oyun örneğine ve koşuya ait en fazla 256 olayı `asset-trace.json` dosyasına al. Süreç geneli yüklemeler bu dosyada yer almaz. [PerfSentinel](../../UnrealExtendedPerfSentinel/README.md#foundation-asset-metrics) için `bEnableFoundationAssetMetrics` açılışta okunur. İki bağlantı da başlangıçta kapalıdır. Shipping’de ayrıntılı izleyici ve dışa aktarma yoktur.
- Aynı harita, platform ve içerikle pilot kapalı ve açık koşuları ayrı kaydet. İlk erişim ve tekrarları ayır. İki Inspector çıktısını depo kökünden `python3 Tests/PluginPlans/asset_metrics.py baseline.json candidate.json` ile karşılaştır. Kayıp olayları ve örnek sayılarını incele. Eksik ölçümü sıfır sayma. Senkron süreyi ve geçiş hazırlığını Insights kare süreleriyle birlikte değerlendir.

## Paketleme öncesi bağımlılık raporu

**Dependencies** sayfasında kök paketleri ve varsa incelenecek adayları virgülle ayır. Adayları boş bırakırsan ulaşılan paketler listelenir. **AlwaysCook rules** Asset Manager’da kayıtlı AlwaysCook birincil varlıkları ekler. **Dynamic roots** kayıtlı proje sağlayıcılarını ve etkinse [SQL cook doğrulamasını](../../UnrealExtendedSQL/Cooking.md) çalıştırır. SQL doğrulaması harici araçlar çalıştırabildiği için yalnız güvenilir yapılandırmayla aç. Taramadan önce içeriği kaydet ve Registry indekslemesinin bitmesini bekle.

```sh
UnrealEditor-Cmd Demo.uproject -run=EFAssetAudit -unattended -NullRHI \
  -Roots=/Game/Maps/Harbor -Candidates=/Game/UI/T_Crate,/Game/Items/BP_Crate \
  -Manager -Providers -MaxDepth=8 -MaxPackages=10000 -RequireComplete
```

Varsayılan çıktı `Saved/AssetAudit.json`. `-Report=` ile başka bir JSON yolu verilebilir. Dosya erişim politikası uygulanır, sınır 64 MiB. Çıkış kodu başarıda 0, `-RequireComplete` açıkken kapsam eksikse 1, geçersiz parametre veya yazma hatasında 2 olur. Test edilmemiş platformu, eksik DLC’yi veya çalışma anında üretilen yolları **Coverage gaps** ya da `-Gaps="DLC not mounted"` ile belirt.

| Sonuç | Yorum |
|---|---|
| Referenced | Kökün kendisi veya hard, soft ve yönetim ilişkileriyle ulaşılan paket. İlk bulunan en kısa yol gösterilir. |
| Not reached from scanned roots | Yalnız seçili kaynaklarda kanıt bulunamadı. Devre dışı kaynaklar raporun notlarında belirtilir. |
| Coverage incomplete | Derinlik veya paket sınırı, eksik katalog, kayıt eksikliği ya da bildirilen bir kapsam sorunu olumsuz çıkarımı engelledi. |

Proje editör modülü `ExtendedFoundationEditor` bağımlılığıyla [`EFAssetAudit::OnGatherSources()`](../Source/ExtendedFoundationEditor/Public/Assets/EFAssetAuditSources.h) olayına abone olabilir. `FSources::Add` ile uzun paket adını ve kaynağı, `Gaps` ile eksik kapsamı bildir. Modül kapanırken aboneliği kaldır. Rapor gerçek cook çıktısını doğrulamaz, varlık silmez ve paketleme kurallarını değiştirmez.

## Ölçüm sonrasında açılabilen sınırlar

Varsayılan `FEFAssetLoadLimits{}` ile istekler motor önceliğini kullanır. Karşılaştırılabilir kayıtlarda arka plan işinin kritik isteği geciktirdiği görülürse, bekleyen istek yokken `ConfigureLoadLimits` çağır. Etkin bir sınır için `AgeSeconds` ve bekleyebilecek grup sayısı `MaxQueued` pozitif olmalıdır. Kuyruk doluysa yeni iş önce ayrılmış boş yuvayı kullanmayı dener. Yer bulamazsa disk erişimi başlatmaz ve teslim anında hâlâ eksik öğelere `NotAvailable` döner.

- `MaxConcurrent` yükleyiciye gönderilmiş grupları sınırlar. Sıfır sınırsızdır. `ReservedCritical` ve `ReservedNormal` toplamı pozitif kapasiteden küçük olmalıdır. Framework zorunlu işleri Critical, görselleri Background olarak gönderir. Eşit sınıf ve öncelikte eski istek önce gelir. Her yaş aralığında sınıf yükselir. Üç aralıktan sonra bekleme sırası belirleyicidir. Gönderilmiş iş tekrar başlatılmaz.
- `BudgetBytes` açık lease’lerde aynı yol için bildirilen en yüksek `EstimatedBytes` değerini bir kez sayar. Bilinmeyenler (`-1`) ayrı raporlanır. Sınıra gelince yalnız isteğe bağlı eksik yolları olan gruplar en fazla bir yaş aralığı boyunca bütçe nedeniyle ertelenir. Kapasite ve zaman aşımı kuralları işlemeye devam eder. Kullanımdaki nesneler zorla bırakılmaz.
- Geri almak için bekleyen işler bittikten sonra boş sınır yapısı gönder. Gerçek CPU ve GPU belleğini ayrıca ölç.

## Doğrulama

[PluginPlans](../../Tests/PluginPlans/README.md) dört eklentili test projesinde `ExtendedFoundation.Assets`, `UnrealExtendedFramework.LoadingScreen.TrackedAssets`, `UnrealExtendedDebug.AssetTrace` ve `PerfSentinel.Telemetry.FoundationAssets` gruplarını denetler. Gameplay ve SQL etkin bir projede ayrıca `UnrealExtendedGameplay.Placement.TrackedPreview`, `UnrealExtendedSQL.Assets`, `UnrealExtendedSQL.Stress.Assets` ve `UnrealExtendedSQL.Editor.CookPackages` çalıştır. Foundation’ı tek başına da derle.

[PlanTrial sonuçları](../../Tests/PluginPlans/Verification.md) ile [bütünleştirme kaydında](../../Tests/IntegratedVerification.md#combined-editor-results) sınanan ortamları kontrol et. Projende aşağıdaki durumları UE 5.6 ve 5.8 için ayrı ayrı doğrula.

| Durum | Beklenen sonuç |
|---|---|
| Hazır, eksik, yinelenen ve yanlış türde yollar | Sonuç sırası korunur. Hatalı öğe diğer öğeleri etkilemez. Boş istekte bile kimlik, sonuçtan önce döner. |
| Aynı yolu kullanan iki istek | İlk isteği iptal etmek diğerinin kullanım hakkını sonlandırmaz. SQL pin'i ile Foundation lease'i iki sırada da bağımsız bırakılabilir. |
| İptal, zaman aşımı ve geç yanıt | Tek sonuç gelir. Geri çağrı içinde yeni bir istek başlatılabilir. İmha edilen Blueprint düğümü bildirim almaz. |
| İki PIE örneği, çöp toplama ve kesintisiz harita geçişi | Kapanan dünyada açık istek kalmaz. Yaşayan oyun örneği ve diğer PIE örneği etkilenmez. |
| Paketli Development ve Shipping | Bir nesne, Blueprint sınıfı, eksik paket ve varsayılan önizleme materyalini dene. Shipping'de editör bağımlılığı ve ayrıntılı iz olmamalı. |

### Yerleşim pilotu

30 Aralık 2026'da [PreviewComparison](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Placement/Tests/EGPlacementAssetTests.cpp) aynı derlemede önce `bTrackPreviewAssets=false`, ardından `true` ile çalıştı. Her iki yol bellekteki motor küpünü ve varsayılan yüzey materyalini kullandı. Süre, B seçimi ile hazır geometrinin ilk gözlemi arasındadır.

| Win64 editör | İlk (ms) | Sonraki 100 ölçümün medyanı (ms) | p95 (ms) | En uzun (ms) | Senkron girişim |
|---|---:|---:|---:|---:|---:|
| PlanTrial 5.8.4, takip kapalı | 0,280 | 0,251 | 0,345 | 0,715 | 0 |
| PlanTrial 5.8.4, takip açık | 16,276 | 16,737 | 17,851 | 18,780 | 0 |
| Stonehollow 5.9.0, takip kapalı | 0,252 | 0,264 | 0,470 | 0,720 | 0 |
| Stonehollow 5.9.0, takip açık | 15,984 | 16,777 | 18,130 | 23,132 | 0 |

Her A → B → kapat döngüsünde geçici bileşen silindi. Bekleyen istek, etkin lease ve tutulan yol sayıları başlangıç değerlerine döndü. Takip açıkken sonuç bir sonraki motor güncellemesinde geldi. Ölçüme editörün güncelleme aralığı da giriyor. Diğer derlemeler sürerken alınan bu NullRHI ölçümleri ilk disk erişimini, GPU maliyetini veya ekrana geliş süresini kapsamaz.
