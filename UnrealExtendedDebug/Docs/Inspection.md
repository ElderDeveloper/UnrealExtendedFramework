# Inspect ve yükleme testleri

F10 → **Inspect** sekmesi aynı `GameInstance` içindeki [FEDbgInspect](../Source/ExtendedDebug/Public/EDbgInspect.h) verilerini gösterir. Proje yalnızca test için izin verdiği aktörleri, sinyalleri ve kamera koşullarını sunar. Shipping derlemesinde bu C++ arayüzü kaldırılır. `bEnabled=false` olduğunda Debug alt sistemi oluşturulmaz.

## Aktör ve kayıt karşılaştırması

```cpp
#include "EDbgSubsystem.h"
#include "EDbgInspect.h"
#include "GameFramework/Actor.h"

#if EXTENDED_DEBUG_ENABLED
void RegisterDepotDoor(AActor* Door)
{
    UEDbgSubsystem* Debug = UEDbgSubsystem::Get(Door);
    if (!Debug || !Debug->GetInspector()) return;
    TMap<FString, FEDbgActorField> Fields;
    Fields.Add(TEXT("Door.Hidden"), [](const AActor& Target) -> TOptional<FEDbgValue>
    {
        return FEDbgValue::Boolean(Target.IsHidden());
    });
    Debug->GetInspector()->RegisterActor(TEXT("DepotDoor"), Door, MoveTemp(Fields));
}
#endif
```

**Next actor** bu dünyaya ait en fazla 16 onaylı aktör arasından seçim yapar. Seçim için saniyede en fazla beş kez, en çok 32 alan okunur. **Clear actor** okumaları durdurur. Zayıf başvuru geçersiz olunca satır işaretlenir. Okuyucular hedefi güçlü başvuruyla saklamamalı, değerleri değiştirmemeli ve sonucu olmayan bir okuma için boş `TOptional` dönmelidir.

Kayıt incelemesinde oyun daha önce edindiği dizin özetini `Inspector->AddSaveSample({2, TEXT("L_Harbor"), 17})` biçiminde iletir. Son iki örneğin şema, kısa harita adı ve kayıt sırası karşılaştırılır. [FESaveSlotInfo](../../UnrealExtendedSave/Source/ExtendedSave/Public/ESaveTypes.h) kullanan projede dördüncü alan olarak `FileFormat` verilebilir. Dosya biçimi ile oyun şeması ayrı karşılaştırılır. Önceki sağlayıcılar biçim vermediğinde sonuç `unknown` olur. Sıfır geçerli bir sürümdür. Bu işlem Save çağrısı yapmaz, dosya bütünlüğünü doğrulamaz. Slot adı, ekran görüntüsü ve serbest açıklama arayüze girmez.

## Çok oyunculu istek

Her isteğe ayrı `FGuid` ver. PerfSentinel etkinse aynı `OccurrenceId` kullanılabilir. İstemcide `ObserveRequest(Id, EEDbgRequestStage::Sent, FPlatformTime::Seconds())` çağır. Projenin yetki denetiminden geçen yanıtla `Accepted` veya `Rejected`, oyuncuda değişiklik görülünce `Applied`, bağlantı kesilirse `Disconnected` ilet. Yalnızca bu istemcinin kararını geri gönder. Ayrı süreçlerin saatleri birbirinden çıkarılmaz. Görülen süre, aynı istemcideki gönderim ve uygulama arasındadır. Sunucu kararının eksikliği ayrı gösterilir. Son 64 kimlik bellekte kalır.

## Görsel karşılaştırma

1. Test haritasında kamerayı ve grafik ayarlarını sabitle. Aynı platformdan alınmış, aynı boyuttaki onaylı SDR görüntüsünü satır sıralı `TArray<FColor>` olarak ver. İlk çalıştırmada boş dizi kullanılabilir. Kamera, grafik profili ve senaryo adları kısa kimliklerdir.
2. Aşağıdaki ayarları testin proje tarafındaki senaryo tanımında sakla. `Ready` oyun tarafından verilen bir koşuldur. Kamera ve grafik ayarlarının gerçekten eşleştiğini, sahnenin yerleştiğini ve performans kaydı yapılmadığını doğrulamalıdır.

```cpp
FEDbgVisualScenario Visual;
Visual.Id = TEXT("DepotDoor");
Visual.Camera = TEXT("DoorCamera");
Visual.Graphics = TEXT("High");
Visual.Platform = FPlatformProperties::PlatformName();
Visual.Size = FIntPoint(1920, 1080);
Visual.Masks.Add(FIntRect(1580, 0, 1920, 120));
Visual.ChannelTolerance = 4;
Visual.AllowedFraction = 0.002;
Visual.SettleSeconds = 0.5;
Inspector->ConfigureVisual(Visual, MoveTemp(ApprovedPixels), Ready);
```

3. F10 → **Inspect → Capture** menüyü ve izleme katmanını gizler. Boyut ve koşullar eşleşince bekleme başlar. Bekleyen ekran görüntüsü isteği, yüksek çözünürlüklü çekim veya kapalı screenshot delegate işlemi erteler. Üst süre 20 saniyedir. Aynı süreçte birden fazla oyun örneği varsa ayrı süreç kullan. Başka bir isteğin kareleri kabul edilmez.
4. Her pikselin en yüksek mutlak RGB kanal farkı toleransı aştığında piksel farklı sayılır. Maskeler sağ ve alt sınırı içermez. Örtüşen maskeler iki kez düşülmez. Maskeler tüm görüntüyü kapladığında ilk referans da dahil olmak üzere `ConfigureVisual` isteği reddeder. Kesilen veya başka bir istekle değişen çekimden referans oluşturulmaz. Örnekte kalan piksellerin en çok %0,2’si farklı olabilir.
5. **Save & review locally** izin verilen `Saved/ExtendedDebug/Visual/<GUID>/` dizininde `review.html`, `scenario.json` ve PNG dosyalarını üretir. Kırmızı-turuncu pikseller değişimleri, mavi alanlar maskeleri gösterir. Dosyalar yereldir ve görüntüler hassas bilgi içerebilir. Referans eksikse yalnızca aday gösterilir. **Accept for session** inceleme açıldıktan sonra, o oturumdaki referansı değiştirir. Kalıcı referans için incelemeden geçirilen `Current.png` dosyasını test projesinin onaylı veri kümesine al.

## InventorySync entegrasyonu

[PlanTrial](../../Tests/PluginPlans/README.md) haritaları üretir ve örnek bağlayıcıyı kurar. Kendi projen için aşağıdaki adımları uygula.

[Örnek bağlayıcı](../Tests/Integration/ExtendedInventoryTest.h) test projesinde kullanılmak üzere eklentinin modülleri dışında durur. Framework ve Debug birbirine bağımlı olmaz. Bu örneği kullanan Development oyun modülünün bağımlılıkları arasında `ExtendedDebug` ve `UnrealExtendedFramework` olmalı. Başlangıç haritası `L_Menu` ve hedef harita `/Game/Maps/L_Harbor` test projesi tarafından paketlenir.

1. Yalnızca test yapılandırmasında `WorldReadinessMaxWaitTime=1.0`, `WorldReadinessPollInterval=0.1` ve `HideDelayAfterWorldReady=0.0` değerlerini kullan. Oyunun kendi envanter veya kayıt servislerini başlatma.
2. Örnek başlığı test modülüne ekle. Yerel oyuncu oluşup ilk haritanın yükleme ekranı kapandıktan sonra `ExtendedInventoryTest::Install(GameInstance, TEXT("/Game/Maps/L_Harbor"), 1)` çağır. Son sayıyı süreçteki her oyun örneği için farklı seç. Test ayrı bir geçici profil kullanır. Aynı oyunda iki test bağlayıcısı kurulmaz.
3. [InventorySameMap](../Tests/Fixtures/InventorySameMap.json), [InventoryHoldLifecycle](../Tests/Fixtures/InventoryHoldLifecycle.json), [InventoryMenu](../Tests/Fixtures/InventoryMenu.json) ve [InventoryHarbor](../Tests/Fixtures/InventoryHarbor.json) dosyalarını test oyununun `Saved/ExtendedDebug/Scenarios` dizinine koy. Çevrimdışı oyunda `Extended.Debug.Run InventorySameMap` ile başla. Her senaryo için yeni bir süreç de kullanılabilir.

```sh
python Scripts/run_playtest.py --executable /build/TestGame --saved /build/Saved --scenario InventoryHarbor --map L_Menu --timeout 90
```

`InventorySameMap` tek haritada bekleyişi, `InventoryMenu` F10 menüsü açılıp kapandığında isteğin korunmasını, `InventoryHarbor` ise 0,4 saniye sonra başlayan harita değişimini sınar. Harita geçişinde süre Framework’ün yeni dünya için belirlediği `ReadinessStartedAtSeconds` değerinden itibaren ölçülür. Deneme aynı bekleme isteğinin kimliğini ve adını arar. Yükleme sonrası ilk saniyede gerçek bir gözlem gereklidir. Ekran erken kapanırsa, açık bir istek gözlenemezse, zaman aşımı kaydı yoksa veya son engellerde `InventorySync` bulunmazsa test geçemez. İki saniyelik denetim yalnızca bekleyiş içindir. Harita yükü olan senaryonun tüm adımı için üst sınır 30 saniyedir.

`InventoryHoldLifecycle` iki adımı aynı oyun örneğinde dener. İlkinde `InventorySync` isteğini 0,4 saniye sonra bırakır. Hazır dünyada ekran aynı çağrıda kapanmalı ve ikinci bırakma etkisiz kalmalı. İkincisinde yeni bir istek açıp oyunu duraklatır. Ekran bir saniyeden önce kapanmamalı, süre dolduğunda son engel `InventorySync` olmalı. Deneme, temizleme sırasında kendi koyduğu duraklatmayı kaldırır.

PlanTrial ile `--inventory-example --capture` kullanıldığında çalıştırıcı Debug ve PerfSentinel’a aynı kimliği verir. Aktif başka bir kayıt varsa örnek onu durdurmaz. Kayıt açılamazsa, tamamlanamazsa ya da sonuçla eşleşmezse deneme başarısız olur.

İsteğe bağlı dördüncü parametre olan işaret işlevini projenin PerfSentinel kayıt çağrısına bağla. [Liman örneği](../../UnrealExtendedPerfSentinel/README.md#transition-bookmarks) `I1_A1_T7_HarborMapLoaded` gibi işaretler üretir. Aynı süreçteki oyun örneği, deneme ve geçiş numarası eşleşmelidir. Test raporunun `RunId` değerini performans kaydı başlamadan önce ortak bağlama ver. Görsel testleri bu kaydın dışında çalıştır.
