# Unreal Extended Framework geliştirme planı

İlk hedef, yükleme ekranının neden açık kaldığını oyunun her aşamasında açıklayabilmek ve unutulan bir bekleme isteğinin oyuncuyu süresiz kilitlemesini önlemek. Bunun için mevcut [UEFLoadingScreenSubsystem](../Source/UnrealExtendedFramework/Systems/Loading/EFLoadingScreenSubsystem.h) genişletilecek. Aşağıdaki aşamalar planlanan çalışmaları, kaynak bağlantıları ise bugünkü davranışı gösteriyor.

## Bugün bir geçiş nasıl işliyor?

1. **Hazırlık.** [Alt sistem](../Source/UnrealExtendedFramework/Systems/Loading/EFLoadingScreenSubsystem.cpp) her oyun örneğinde (`GameInstance`) harita olaylarına bağlanır. Başlangıçta arka planları, ipucu yazı tipini ve katman materyallerini Foundation üzerinden asenkron yüklemeye başlar. Yükleme tanıtıcısını oturumlar arasında saklar. Adanmış sunucu bu ön yüklemeyi atlar.
2. **Harita değişimi.** `PreLoadMapWithContext` yalnızca ilgili oyun örneğinde eski hazır olma denetimini durdurur. Otomatik gösterim açıksa ekranı hazırlar. Elle yönetilen akışta oyun `ShowLoadingScreen` çağırabilir, `GetMapTravelDelay` değerini bekleyip geçişi kendisi başlatabilir. Varsayılan 0,25 saniyelik gecikmeyi uygulamak oyunun sorumluluğundadır.
3. **Sunum.** Oyun iş parçacığı harita yüklerken MoviePlayer, sonrasında oyun görüntüsünün (viewport) üzerindeki [Slate bileşeni](../Source/UnrealExtendedFramework/Systems/Loading/Widget/SEFLoadingScreenWidget.cpp) ekranı taşır. İkisi de aynı oturumda seçilen resmi ve ipucunu kullanır. Proje kendi görünümünü `SetWidgetFactory` ile verebilir. Varsayılan ayarlarda `PostLoadMapWithWorld` sırasında MoviePlayer durdurulur ve viewport katmanı yeniden kurulur.
4. **Hazır olma.** Aktörlerin başlatılması, açık bekleme istekleri, akışla yüklenen seviyeler, World Partition ve C++ hazır olma sorguları değerlendirilir. [Ayarlar](../Source/UnrealExtendedFramework/Systems/Loading/Data/EFLoadingScreenSettings.h) içindeki `bWaitForWorldPartitionBeforeHiding` hem klasik seviye akışını hem World Partition kontrolünü yönetir. Bir koşul tekrar bozulursa `HideDelayAfterWorldReady` sayacı sıfırlanır. MoviePlayer için tanımlanan asgari gösterim süresi ayrı işler.
5. **Kapanış.** Dünya hemen hazırsa ve ek gecikme yoksa ekran aynı çağrıda kapanabilir. Aksi hâlde core ticker varsayılan olarak 0,1 saniyede bir denetler. Süre gerçek zamanla ölçülür. Duraklatma sayacı durdurmaz. Varsayılan üst sınır 60 saniyedir. Sıfır bu sınırı kaldırır.

## P0 · İlk teslimat — harita değişmeden açılan ekranın zaman aşımı

**Tekrar üretme.** Test için `WorldReadinessMaxWaitTime` değerini bir saniyeye indir. Oynanabilir bir haritada, geçiş ve hazır olma denetimi tamamlandıktan sonra `RequestLoadingScreenHold(TEXT("InventorySync"))` çağır. Dönen kimliği serbest bırakma ve yeni harita açma. Bugünkü kod viewport katmanını açar. Hazır olma denetimi son istek bırakıldığında veya harita yüklemesinden sonra başlar. Bu örnekte ikisi de gerçekleşmediği için zaman aşımı çalışmaz.

İlk değişiklik yalnızca bu boşluğu kapatsın. Yeni bir genel geçiş API’si bu düzeltmenin önkoşulu olmayacak.

- İlk bekleme isteği görünür katmanı açtığında, devam eden harita veya hazır olma denetimi yoksa başlangıç zamanını kaydet. Mevcut core ticker üzerinden süreyi izle. İkinci isteğin eklenmesi ya da ilk isteğin bırakılması süreyi uzatmasın.
- Son istek süresi içinde bırakılırsa bekleme sayacını kapatıp mevcut `BeginWorldReadinessWait` yoluna geç. Dünya kontrollerinin ve ek gösterim süresinin başlangıcını koru. Beklerken harita değişirse denetimi `PreLoadMap` sırasında devret. Eşleşen `PostLoadMap` sonrasında hazır olma süresini yeniden başlat.
- Süre dolunca kalan kimlikleri, nedenleri ve geçen süreyi bir kez kaydet. İstekleri temizle ve ekranı kapat. Geç gelen eski bir `ReleaseLoadingScreenHold` yeni isteği etkileyemesin. Oyun iş parçacığı tamamen bloke olursa ticker ancak çalışabildiği ilk karede müdahale edebilir.
- Elle `HideLoadingScreen` ve `HideAllLoadingScreens` çağrıları bugünkü gibi denetimi ve görünümü kapatsın, mevcut istekleri korusun. Alt sistem kapanırken bütün kayıtları temizlesin. Viewport bulunmadığında istek, hazır olma sorguları için izlenmeye devam etsin.

**Teslim ölçütü.** [Mevcut testlerin](../Source/UnrealExtendedFramework/Tests/) yanına yükleme testleri ekle. İlk test düzeltmeden önce takılmayı yakalasın. Kontrollü saatle bir saniyenin hemen öncesini ve sınırdaki ilk denetimi doğrula. İki istek, ters sırayla bırakma, çift bırakma, duraklatma, sıfır sınır, açıkken yeni harita ve elle gizleme durumlarını kapsa. Her testten sonra etkin ticker, katman ve bekleme sayısını beklenen değerle karşılaştır.

| Test akışı | Beklenen sonuç |
|---|---|
| Aynı haritada `InventorySync` hiç bırakılmıyor. | Bir saniye dolduktan sonraki ilk denetimde ekran kapanır. `HasLoadingScreenHolds()` ve `IsLoadingScreenVisible()` artık `false` döndürür. |
| Aynı haritada istek 0,4 saniye sonra bırakılıyor. | Dünya hazırsa ve ek gecikme yoksa ekran hemen kapanır. Eski zaman aşımı sonraki oturuma taşınmaz. |
| İstek açıkken `L_Menu → L_Harbor` geçişi başlıyor. | Mevcut `PostLoadMap` denetimi süreyi harita yüklendikten sonra başlatır. Haritayı yüklemek için geçen süre bu sınırdan düşülmez. |
| Süre sınırı sıfır, istek açık. | Bir saniye sonra ekran hâlâ görünür. Test sonunda istek bırakılınca normal kapanış gerçekleşir. |

## P1 · Geçişin durumunu oyun ve Blueprint ile paylaşma

Her geçiş için aynı oyun örneği içinde artan bir kimlik ve salt okunur durum kaydı öneriliyor. Kayıtta kaynak ve hedef harita, aşama, başlangıç zamanı, son engeller ve sonuç bulunsun. Harita değişmeden yapılan yüklemede hedef alanı boş kalabilsin. Ekran görünürlüğü ve dünyanın hazır olması ayrı alanlar olsun. Örneğin engeller kalktıktan sonra ek gösterim süresi dolana kadar dünya hazır, ekran hâlâ görünür olabilir.

- Oyun bu kaydı tek çağrıyla okuyabilsin ve aşama değişikliklerini dinleyebilsin. Başarı, zaman aşımı, iptal ve yükleme hatası ayrı sonuçlar üretsin. Bir geçiş yalnızca bir kez sonuçlansın. Sonucu yayımlamadan önce eski tanıtıcıları kaldır ki dinleyicinin başlattığı geçiş yanlışlıkla kapanmasın.
- Bugün `DescribeReadinessBlockers` sorguları tekrar çağırabiliyor. Her denetimde sorgu sonucunu bir kez alıp tanı kaydında aynı değeri kullan. Henüz çalıştırılmayan sorguları “değerlendirilmedi” olarak göster. Mevcut C++ kaydını koruyarak isteğe bağlı sorgu adı ekle. Örneğin `PlayerState` engeli ile görünmeyen bir alt seviyeyi ayırt et.
- Başarısız yüklemede boş dünya, kaybolan hedef, arka arkaya geçiş ve kopan bağlantı için açık sonlandırma yolları tanımla. Boş dünya geldiğinde çoklu PIE oturumlarının sahipliğini yalnızca ortak olaydan çıkarmaya çalışma. İlgili dünya bağlamını ve geçiş kimliğini doğrula. Eski geçişin gecikmiş yanıtlarını bırak.
- [Foundation asenkron düğüm tabanıyla](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Async/EFAsyncActionBase.h) belirli bir geçişin sonucunu bekleyen Blueprint düğümü ekle. Düğüm iptal edilince kendi dinleyicisini kaldırsın. Geçişi iptal etme yetkisi sahibinde kalsın. Harita yüklemesi motora devredildiyse iptal yalnızca ilgili beklemeyi ve sunumu sonlandırsın. Eski düğüm adları, pinler, ayar anahtarları, tamsayı bekleme kimlikleri ve özel widget fabrikası desteklenmeye devam etsin.

### Örnek akış · L_Menu → L_Harbor

1. Haritalar arasında yaşamaya devam eden bir `GameInstance` yöneticisi geçişi başlatır. Geçiş kimliğini alır ve `InventorySync` isteğini harita değişmeden kaydeder.
2. Oyun tek oyuncuda `OpenLevel` çağırır. Çok oyunculu sürümde harita değişimini yetkili sunucu başlatır. İstemci yerel ekranı ve kendi hazır olma koşullarını izler.
3. Liman yüklendiğinde oyuncunun envanteri henüz gelmediyse katman açık kalır. Doğru geçişe ait veri geldiğinde yönetici kendi isteğini bırakır. Aktörler ve gerekli seviyeler hazır olduğunda ek gecikme tamamlanır, ekran kapanır.
4. Veri gelmezse sonuç zaman aşımıdır. Oyun son engeli okuyup yeniden deneme veya menüye dönme seçeneği sunar. Yeniden deneme yeni bir kimlik alır. Önceki yanıt başarı üretemez.

## P2 · Asenkron kaynak hazırlığı ve seviye geçişleri

[EFAssets](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Assets/EFAssetLoading.h) ön yüklemeyi başlatır. Ekran erken açılırsa `Resolve` diskten eşzamanlı okuyabilir. Materyaller `LoadSynchronous` kullanır. Dokular için `WaitForStreaming`, editörde ayrıca derleme beklemesi vardır. İlk görüntünün gecikmesini araştırırken bu süreleri harita yükleme süresinden ayrı ölç.

1. İsteğe bağlı bir geçiş profiliyle gerekli oyun varlıklarını ve isteğe bağlı görselleri ayır. Yol listesini tekilleştir. İstek kaydını çağrıdan önce oluştur çünkü [boş bir liste](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Assets/EFAssetLoading.cpp) tamamlanma işlevini hemen çalıştırabilir. Geçersiz yolları ve sonuçtaki eksikleri tek tek denetle.
2. Hızlı gösterim seçeneğinde `TryResolve` ile hazır kaynakları kullan. Eksik görsel için düz renk ve varsayılan yazı tipini seç. Hazır olmayan materyali atla. Bu seçenekte widget oluşturulurken doku bekleme yoluna girilmediğini doğrula. Gerekli oyun varlığı eksikse hatayı projeye ilet. Eski projelerin sunum davranışını varsayılan olarak koru.
3. Yükleme tanıtıcılarını kullanım boyunca sakla. İptalde ve oturum sonunda bırak. Yükleme iş parçacığındaki Slate çizimi yalnızca önceden hazırlanan verilere erişsin. Ekrandaki ilerleme, ölçülebilen kaynaklar için tamamlanan öğe sayısını, diğer aşamalarda aşama adını göstersin.
4. Aynı dünyada alt seviye değişimi, World Partition ve kesintisiz sunucu geçişini ayrı ayrı dene. Her akışta çalışan motor olaylarını kaydet. Harita olaylarının gelmediği durumda oyun açıkça bekleme başlatıp bırakabilsin.

## P3 · Oyuncu deneyimi ve üretim araçları

| Alan | Mevcut kapsam | Sonraki teslimat ve kontrol |
|---|---|---|
| Pencere ve odak | [Widget yardımcıları](../Source/UnrealExtendedFramework/Libraries/Widget/EFWidgetLibrary.h) ve [arayüz komutları](../Source/UnrealExtendedFramework/Interfaces/UI/EFUISemantics.h) var. | Yerel oyuncu başına pencere sırası, modal pencere ve geri komutu ekle. İkinci pencere kapanınca önceki odak geri gelsin. |
| Bildirimler | Foundation [mesaj sistemi](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFMessageSubsystem.h) olay taşıyor. | Öncelikli kuyruk, yinelenen bildirimleri birleştirme ve yükleme sırasında erteleme ekle. Tek hata tek kez gösterilsin. |
| Girdi | [Bağlam önceliği](../Source/UnrealExtendedFramework/Systems/Input/EFInputMappingComponent.h), geçici eşleme ve [tuş profilleri](../Source/UnrealExtendedFramework/ModularSettings/Settings/InputBinding/EFInputBindingSubsystem.h) mevcut. | Pencere açılınca geçici eşleme al. İptalde yalnız onun tanıtıcısını bırak. Bölünmüş ekranda diğer oyuncunun girdisini koru. |
| Ses ve sinematik | [Ses ayarları](../Source/UnrealExtendedFramework/ModularSettings/Settings/Examples/EFAudioSettings.h) ve [altyazı oynatımı](../Source/UnrealExtendedFramework/Systems/Subtitle/EFSubtitleSubsystem.h) mevcut. | Geçişte müziği kısma ve geri alma ekle. Projenin sinematik bitiş ve atlama olaylarını aynı temizleme yoluna bağla. Kullanıcının kalıcı ses ayarı değişmesin. |
| Erişilebilirlik | [Altyazı tercihleri](../Source/UnrealExtendedFramework/Systems/Subtitle/UserSettings/EFSubtitleUserSettings.h) metin boyutunu, arka planı ve konuşmacı etiketini kapsıyor. | Hareket azaltma, yüksek kontrast ve uzun çeviriler için yükleme profili sun. Klavyeyle yeniden denemeyi doğrula. |
| Data Asset ve Blueprint | [Ayar kapsayıcısı](../Source/UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h), [altyazı verisi](../Source/UnrealExtendedFramework/Systems/Subtitle/Data/EFSubtitleDataAsset.h) ve [asenkron testler](../Source/UnrealExtendedFramework/Tests/EFAsyncLibraryTests.cpp) örnek oluşturuyor. | Geçiş profillerini mevcut editör modülünde doğrula. Eksik referansı ve hatalı materyal alanını paketlemeden önce bildir. Örnek Blueprint yanlış kimlikle tamamlanamasın. |

## Sorumluluklar ve sürüm doğrulaması

Framework geçişin yaşam döngüsünü yönetir. Oyun, ekran görünürlüğünü ve etkin bekleme durumunu [Debug alt sistemine](../../UnrealExtendedDebug/Source/ExtendedDebug/Public/EDbgSubsystem.h) iletebilir. [Debug planındaki](../../UnrealExtendedDebug/Docs/DevelopmentPlan.md) testler bu iki değeri izler. [PerfSentinel planında](../../UnrealExtendedPerfSentinel/Docs/DevelopmentPlan.md) aynı geçiş kimliğiyle başlangıç, harita yükleme ve kapanış süreleri karşılaştırılır. Bu amaçla oyun etkin kayda [işaretler](../../UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinel/PerfSentinelConsoleCommands.cpp) ekleyebilir. Bu bağlantılar isteğe bağlıdır. Extended ailesinden yalnızca Foundation ve Framework etkin olduğunda tüm yükleme testleri geçmelidir.

Her aşamada UE 5.6 ve 5.8 için editör ve paketlenmiş Development derlemelerini dene. UE 5.6’da ışın izleme geometrisinin aynı karede iki kez güncellenmesini önlemek için `bAllowEngineTickDuringMoviePlayerLoadingScreen` varsayılan olarak kapalı kalsın. İki sürümdeki farklı `GetUsedTextures` çağrılarını derle. Tek ve çift PIE, bağımsız istemci, adanmış sunucu ve Shipping açılışını doğrula. Soğuk ve sıcak önbellek sonuçlarını ayrı kaydet. Aynı haritada ilk görünür kareyi, harita yükünü ve hazır olma beklemesini önceki sürümle karşılaştır. Çalıştırılmayan senaryoları doğrulama raporunda açıkça belirt.
