# Unreal Extended Debug geliştirme planı

**Uygulama durumu.** Komut, izleme ve giriş testleri artık etkin bir alt sistem gerektiriyor. Devre dışı yapılandırmanın kontrolü ayrı bir testte. Süresi geçen değerler ekrana çizilmeden de temizleniyor. PIE kısayolları odaktaki oyun penceresini denetliyor. İlk senaryo doğrulayıcısı ve örnek kapı senaryosu hazır. Otomatik çalıştırma ve sonuç kaydı planlanıyor. Gerçek editör ve paket doğrulaması bekliyor.

## İlk hedef

Bir testçi, paketlenmiş Development sürümünde aynı kapıyı üç kez açmayı deneyip hangi denemede anahtarın tüketildiğini ve kapının kapalı kaldığını gösterebilmeli. Geliştirici, testçinin gönderdiği senaryoyu aynı başlangıç koşullarında yeniden çalıştırıp düzeltmeyi doğrulayabilmeli.

**İlk teslim** tek oyunculu bir test haritasında çalışan otomatik senaryo, olay zaman çizelgesi ve yerel sonuç dosyasıdır. Mevcut komutlar, izlenen değerler ve oyun içi menü bu çalışmaya temel oluşturur. Girdi kaydı, çok oyunculu inceleme ve görsel karşılaştırma sonraki aşamalarda ele alınabilir.

## Bugün hangi parçalar var?

[Eklenti tanımı](../UnrealExtendedDebug.uplugin) tek bir çalışma zamanı modülü içeriyor. Aşağıdaki öneriler `ExtendedDebug` içinde, mevcut Foundation bağımlılığıyla uygulanabilir. Projeye özgü eylemleri ve gözlemleri oyun kendi kodundan kaydeder.

| Alan | Mevcut davranış | Geliştirilecek bölüm |
|---|---|---|
| Komut çalıştırma | [UEDbgSubsystem](../Source/ExtendedDebug/Private/EDbgSubsystem.cpp) her oyun örneğinde komutları kaydedip çalıştırıyor. | Adımları sıralama, sonuç bekleme, koşul doğrulama ve iptal |
| Canlı inceleme | [F10 menüsü](../Source/ExtendedDebug/Private/EDbgMenu.cpp) komutları, servis durumunu, son mesajları, analitik olaylarını ve izlenen değerleri gösteriyor. | Seçili nesnenin durum geçmişi ve aynı zaman çizelgesinde ilişkilendirilmiş olaylar |
| Girdi | `FEDbgInputProcessor` menü tuşunu ve oyun kumandası kısayolunu dinliyor. | Oyun eylemlerini kaydetme ve aynı oyuncu için yeniden oynatma |
| Ağ | [UEDbgCheatComponent](../Source/ExtendedDebug/Private/EDbgCheatComponent.cpp) sunucuda çalışacak komutlar için oyuncu denetleyicisine ekleniyor. Sunucu `bAllowRemoteCheats` ve `bRunOnServer` değerlerini denetliyor. | Sunucu onayı, istemcide görülen sonuç ve aralarındaki gecikme |
| Doğrulama | [Otomasyon testleri](../Source/ExtendedDebug/Private/Tests/EDbgTests.cpp) komutları, argümanları, nesne ömrünü ve izlenen değerleri kapsıyor. | Oyun akışı, tekrar üretim, kayıt inceleme ve ekran görüntüsü testleri |

## Aşama 1 · Tekrarlanabilir oyun testi

### Testçinin izleyeceği akış

Önerilen **F10 → Senaryolar → Depo kapısı** akışında testçi haritayı, başlangıç durumunu ve tekrar sayısını görür. **Çalıştır** düğmesine bastığında menü kapanır. Sürekli entegrasyon (CI) aynı çalıştırıcıyı menü açmadan çağırır. Örnek haritayı, test profilini, eylemleri ve gözlem alanlarını oyun projesi sağlar. Test haritası Development paketine açıkça dahil edilir.

| Adım | Yapılacak işlem | Beklenen gözlem |
|---|---|---|
| 1 | `L_DepotTest` haritasındaki geçici test profilini sıfırla. | Oyuncu kapının önünde, `KeyCount = 1` ve `Door.Open = false`. |
| 2 | `DepotDoor` için etkileşim sonucunu dinlemeye başla ve `Interact` eylemini bir kez çağır. | İki saniye içinde aynı oyuncu ve kapı için etkileşim tamamlanır. |
| 3 | Kapı ve envanter değerlerini birlikte kontrol et. | `Door.Open = true` ve `KeyCount = 0`. |
| 4 | Test profilini temizle ve aynı başlangıç değerleriyle tekrarla. | Üç deneme için ayrı sonuçlar ve her başarısız denemenin ilk sapma noktası kaydedilir. |

İkinci denemede etkileşim tamamlanmış ve anahtar tüketilmiş, fakat kapı kapalı kalmışsa rapor **2. deneme · 3. adım · Door.Open · beklenen true · gözlenen false** satırını gösterir. Geliştirici senaryo sürümünü ve başlangıç koşullarını doğrulayıp aynı denemeyi yeniden çalıştırır. Böylece etkileşim mesajının hiç ulaşmadığı bir hatayı kapının durum güncellemesindeki hatadan ayırabilir.

### Uygulama sırası

1. **Senaryoyu doğrula.** [EDbgScenario::Validate](../Source/ExtendedDebug/Public/EDbgScenario.h) oyun iş parçacığında bellekteki JSON metnini [EFJson::ParseObject](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Json/EFJsonTypes.h) ile denetliyor. Sürüm 1 için sınırlar 16.384 TCHAR, 1–10 tekrar, 1–32 adım, adım başına 1–30.000 ms ve 1–8 gözlem. Proje haritayı, geçici profili, izin verilen eylemleri ve gözlem türlerini belirliyor. İsteğe bağlı tohum bir int32. [Depo kapısı örneğinde](../Tests/Fixtures/DepotDoor.json) ilk blok başlangıç koşullarını, ikinci blok etkileşimi ve sonrasındaki gözlemleri tarif ediyor. [Testler](../Source/ExtendedDebug/Private/Tests/EDbgScenarioTests.cpp) geçersiz girdileri de kapsıyor. Dosyadan okuma eklendiğinde boyutu okuma öncesinde de sınırla.
2. **Çalıştırıcıyı oyun örneğine bağla.** `UEDbgSubsystem` her `GameInstance` için tek etkin senaryo tutsun. İkinci başlatma isteği ilkini bozmadan reddedilsin. Oyun yalnızca test için izin verdiği eylemleri ve türü belli gözlemleri kaydetsin. Test dosyası [yerleşik](../Source/ExtendedDebug/Private/ExtendedDebugModule.cpp) `UnlockAchievement` ve `AnalyticsConsent` komutlarını çağıramasın. `RunCheat` sonucundan oyun eyleminin başarılı olduğu çıkarılamaz. İstemci, sunucu isteğini gönderdiğinde de `true` alabilir.
3. **Olayı kaçırmadan bekle.** [Foundation mesajları](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFMessageSubsystem.h) eşzamanlı ve iç içe iletilebilir. Beklenen adım ile dinleyicisini eylemden önce kaydet. Eşleşen sonucu bir kez al, eylem çağrısı döndükten sonra gözlemleri kontrol et. Beklemeyi duraklatma ve `TimeDilation` değerinden bağımsız, monoton saatle ölç. Geç kalan veya yinelenen olayın sonraki adımı ilerletemediğini sına.
4. **Tek sonuç üret.** Başarı, koşul hatası, zaman aşımı, iptal ve hazırlık hatasını ayır. Beklenmedik harita değişiminde, eylem sahibi yok edildiğinde ve alt sistem kapanırken işlemi sonlandır. Her çıkışta dinleyicileri kaldır, geçici profili temizle ve sonucu bir kez bildir. Temizlik başarısızsa yeni deneme başlatma.

### Etkileşimi doğru denemeyle eşleştirme

[Debug modülü](../Source/ExtendedDebug/Private/ExtendedDebugModule.cpp) bugün Foundation 1.2 gerektiriyor. [Oyun eylemleri](../../ARCHITECTURE.md#modules-and-buildcs) Foundation 1.5 ile geldi. Bu entegrasyonu oyun projesi sağlasın. Debug yalnızca kaydedilen test eylemini ve gözlemi bilsin. Böylece örnek kapı senaryosu Gameplay olmadan da sınanabilir.

- Oyun [FEFGameplayAction](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFGameplayAction.h) kullanıyorsa yetkili dünyada `EFGameplayActions::Channel` kanalını dinlesin. Önce [IsValidForWorld](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Messages/EFGameplayAction.cpp) ile iletinin dünyaya uygunluğunu kontrol etsin. Sonra `EFGameplayActions::InteractionCompleted` etiketini, eylemi başlatan aktörü, hedefi ve etkileşim kimliğini doğrulasın. İstemcide ayrıca sunucudan gelen durum güncellemesini izlesin.
- [Gameplay etkileşim bileşeni](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/InteractionSystem/EGInteractionSystemComponent.cpp) `PublisherId` ve `Sequence` atamadan da geçerli tamamlanma olayı yayımlar. Tekrarlanabilir iletilerde bu iki alan birlikte varsa yinelenenleri ayıkla. Tek seferlik olaylarda deneme ve adım kimliğini oyun taşısın. Eski yanıtı ayırt edecek veri yoksa sonucu belirsiz say ve testi geçirme.

### Zaman çizelgesi ve hata raporu

Her olayda deneme ve adım kimliği, yerel sıra numarası, başlangıçtan geçen süre, kare ve ağ rolü bulunsun. Eylem, onay ve değer değişimini ayrı satırlarda göster. İlk sapmayı halka tampondan ayrı sakla. [Mesaj geçmişi](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFMessageSubsystem.h) yalnızca kanal, veri türü, dinleyici sayısı ve zamanı tutar. Olay anında izin verilen değerleri kopyala. `GetWatches` süresi dolmuş değerleri okuma sırasında temizliyor. Yalnızca yazan sunucularda yazma işlemi de saniyede en çok bir kez temizlik yapıyor. Her okuma eski girdileri kaldırabileceğinden bir listeyi dolaşırken tek okumanın sonucunu kullan. Sayısal kontrollerde oyunun türü belli değerlerini kullan.

**Önerilen CI akışı**

1. CI, kimliğiyle seçtiği doğrulanmış senaryoyu çevrimdışı test profili ve benzersiz bir `RunId` ile başlatsın. Oyuncunun kayıtlarına, gerçek hesaplarına veya canlı servislere dokunulmasın. Çalıştırıcı menünün çizilmesine ihtiyaç duymasın.
2. Senaryo kimliğini sabit bir test dizinindeki dosyaya eşleştir. Çıktıyı `Saved/ExtendedDebug/Runs/<RunId>/` ile sınırla. Dışarıdan yol kabul etme ve kimlikleri doğrula. Girdi, geçici dosya ve nihai çıktı için tam yolları oyun iş parçacığında [EFJson::IsFileAccessAllowed](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Json/EFJsonTypes.h) ile denetle. [Framework politikası](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/UnrealExtendedFramework.cpp) kurulmamışsa da dizin sınırı geçerli olsun.
3. `result.json` dosyasına şema ve senaryo sürümünü, çalıştırma kimliğini, derlemeyi, platformu, koşulları ve her denemenin adım sonuçlarını yaz. Yeniden çalıştırmak için doğrulanmış senaryonun kopyasını ve kullanılan tohumu sakla. İlk sapma beklenen ve gözlenen değeri içersin. Geçici dosya tamamlanınca nihai adla yayımla. CI yalnızca kendi kimliğini taşıyan eksiksiz raporu kabul etsin. CI, kilitlenen süreci dışarıdan bir süre sınırıyla durdursun. Kilitlenme, eksik veya eski rapor altyapı hatası sayılsın. İptal edilen ya da atlanan deneme başarılı sayılmasın.

**İlk kabul testi** ikinci denemedeki kasıtlı kapı hatasını üçüncü adımda yakalamak ve düzeltme sonrası üç temiz tekrarı doğrulamaktır. Tamponu taşırarak ilk sapmanın korunduğunu, dosya yazma reddedildiğinde yanlış başarı üretilmediğini de kontrol et.

## Aşama 2 · Girdi kaydı ve senaryo düzenleyicisi

Testçi kaydı F10 menüsünden açıkça başlatsın. Oyun, izin verilen eylem adını, yerel oyuncu numarasını, basma veya bırakma evresini ve gerekiyorsa eksen değerini bildirsin. Menü açıkken, metin alanında veya odak kaybında kaydı duraklat. Sohbeti, parolaları ve sistem genelindeki tuşları toplama. Yeniden oynatma aynı oyun eylemi işleyicisini kullansın. Oynatma sırasında canlı girdilerin aynı eylemi ikinci kez tetiklemesini önle ve iptal tuşunu erişilebilir tut. Odak kaybında ve iptalde basılı kalan eylemleri bırak.

**Odak testi.** F10 ve kumanda kısayolları PIE içinde odaktaki viewport veya menüye yönlendiriliyor. Farklı kullanıcıların kumanda tuşları birleşmiyor. Bölünmüş ekranda menü hâlâ ilk yerel oyuncuyu kullanıyor. İki PIE penceresinde ikinci pencereye odaklan. Bölünmüş ekranda ikinci oyuncuyu seç. Her iki durumda da yalnızca seçilen oyuncu etkilenmeli.

**Senaryo düzenleyicisi** mevcut Slate menüsünde kayıt kırpma, adım sıralama, gözlem ekleme ve doğrulama sunabilir. Testçi uzun bir beklemeyi “kapı hazır olana kadar bekle” koşuluna çevirebilsin. Değişiklikleri yeni bir sürüme yaz. Uyumsuz eylem eşlemesini başlamadan bildir. Fizik ve kare süreleri farklılaşabildiği için 30 ve 60 FPS denemelerinde aynı oyun sonuçlarını ve ilk sapmayı karşılaştır.

## Aşama 3 · İhtiyaca göre inceleme araçları

- **Çalışma zamanı inceleyicisi.** Testçi seçtiği aktörün izin verilen alanlarını, son güncelleme zamanını ve değişimleri izleyebilsin. Salt okunur görünüm zayıf nesne başvuruları kullansın. Aktör yok olduğunda satırı geçersiz olarak işaretle. Tüm dünyayı her karede tarama.
- **Çok oyunculu hata ayıklama.** İstemci isteğini, yetkili sunucunun kararını ve istemcide görülen değişikliği aynı istek kimliğiyle eşleştir. Proje PerfSentinel kullanıyorsa o isteğin `OccurrenceId` değerini paylaş. Foundation mesajları oyun örneğine özeldir. Ağdaki gözlemleri proje kendi izinli kanalıyla aktarabilir veya test sonrasında ayrı raporlar birleştirilebilir. Saat farkı ve belirsizliği bilinmiyorsa süreleri her süreçte ayrı hesapla. İki istemciyle gecikme, ret ve bağlantı kopmasını dene. Diğer oyuncunun özel verileri raporda görünmemeli.
- **Kayıt inceleyicisi.** Save kullanan proje [şema sürümü, harita ve kayıt sırası](../../UnrealExtendedSave/Source/ExtendedSave/Public/ESaveTypes.h) gibi alanları sunabilir. [GetSlots](../../UnrealExtendedSave/Source/ExtendedSave/Private/ESaveSubsystem.cpp) bellekteki dizinin kopyasını verir. İki test noktasının özetini karşılaştırırken küçük resimleri ve serbest metinleri dışarıda bırak. Bu özet dosya bütünlüğünü doğrulamaz. İnceleme sırasında yükleme, yazma, silme veya bulut eşitlemesi başlatma. Etkin kayıt ve dosya içerikleri değişmeden kalmalı.
- **Ekran görüntüsü karşılaştırması.** Kamerayı, çözünürlüğü, grafik ayarlarını ve hedef platformu sabitle. Görüntü yerleşince Debug katmanını gizle. Hareketli alanları maskeyle dışarıda bırak. Renk toleransını ve izin verilen farklı piksel oranını senaryoda sakla. Eşik aşılınca referansı, yeni görüntüyü ve fark görüntüsünü birlikte sun. Eksik referansı açıkça bildir. Yeni referans ancak inceleme sonrasında kabul edilsin. [PerfSentinel de](../../UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinel/PerfSentinelRuntimeMonitor.cpp) aynı `FScreenshotRequest` mekanizmasını kullanıyor. Görsel testleri performans ölçümlerinden ayrı çalıştır. Eşzamanlı istek varsa çekimi ertele.

## Diğer eklentilerle çalışma

### İkinci test örneği · Envanter yanıtı gelmiyor

[Framework planındaki](../../UnrealExtendedFramework/Docs/DevelopmentPlan.md) iki durumu ayrı senaryolarla sına. Oyun, [yükleme alt sisteminin](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingScreenSubsystem.h) sunduğu `HasLoadingScreenHolds()` ve `IsLoadingScreenVisible()` değerlerini Debug'a açsın. Her denemeye tek istekle ve temiz bir başlangıç durumuyla başla. Debug menüsü ve yükleme katmanı aynı görüntü önceliğini (`10000`) kullanıyor. Testi başlatınca menüyü kapat. F10 menüsünün açılıp kapanmasının bekleme isteğini değiştirmediğini ayrı dene. Aşağıdaki süreler test profiline özgüdür.

1. **Aynı haritada bekleme.** Görüntü alanı olan bir istemcide süre sınırını 1 saniye, denetim aralığını 0,1 saniye ve ek gecikmeyi sıfır seç. Dünya hazırken `InventorySync` isteğini oluştur ve bırakma. İki sorgu da ilk saniye dolana kadar `true`, süre dolduktan sonraki ilk Framework denetiminde `false` dönmeli. Kesin sınır Framework testinde kontrollü saatle doğrulanır. Debug testinde iki saniye yalnızca takılan denemeyi kesmek içindir. Erken kapanışı veya eksik gözlemi başarı sayma. Son gözlemi kaydettikten sonra açık kalan test isteğini bırak.
2. **Harita geçişinde bekleme.** Çalıştırıcı beklenen harita değişimini desteklediğinde bu testi ekle. Tek geçiş `L_Menu → L_Harbor` olsun. İstekten 0,4 saniye sonra geçişi başlat. Aynı bir saniyelik sınırı, yeni dünyanın eşleşen `PostLoadMapWithWorld` olayından itibaren ölç. Eski dünyadaki dinleyicileri kaldır ve gözlemleri yenisine bağla. Gecikmiş yanıtın sonraki denemeyi tamamlamadığını doğrula. İki testte de görünürlük tek başına kapanış nedenini açıklamaz. Framework P1 tamamlandığında bildirilen sonucu ve engelin adını da doğrula.

**İsteğe bağlı performans kaydı.** Oyun, [kayıt başlamadan önce](../../UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinel/PerfSentinelConsoleCommands.cpp) ortak `RunId` değerini ayarlar. Etkin kayıtta `PerfSentinel.Bookmark I1_A1_T7_HarborMapLoaded` etiketi birinci oyun örneğinin ilk denemesinde kimliği 7 olan geçişin harita yüklemesini tamamladığını gösterir. P1 öncesinde geçiş numarasını test projesi verir. İki PIE örneğinde aynı numara kullanıldığında olaylar karışmamalı. [PerfSentinel planı](../../UnrealExtendedPerfSentinel/Docs/DevelopmentPlan.md) bu aralıkların kare süreleriyle karşılaştırılmasını açıklar.

### Rapor paylaşımı

[Foundation analitik geçmişi](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp) ile `OnEventRecorded`, gönderim izni denetlenmeden önce güncelleniyor. Menüde görünen geçmişi veya ham komut argümanlarını rapora kopyalama. Analitik kapalıyken, izin reddedildiğinde ve durum bilinmediğinde test çalışmalı, örnek kişisel veriler çıktıda bulunmamalı.

[Atlassian penceresi](../../UnrealExtendedAtlassian/Source/UnrealExtendedAtlassianEditor/ExtendedAtlassianBugReportDialog.cpp) editörün o anki görüntüsünü, bağlamını ve günlük sonunu ekleyebilir. Paketlenmiş oyunun Debug raporunu otomatik içe aktarma desteği yok. Testçi gözden geçirdiği özeti isterse elle aktarır, ilgisiz ekleri kapatır ve gönderimi kendisi onaylar. Extended ailesinden yalnızca Debug ve Foundation açıkken temel kapı testi ve yerel rapor akışı çalışmalıdır.

## Güvenlik, maliyet ve sürüm kabulü

- [Derleme kuralı](../Source/ExtendedDebug/ExtendedDebug.Build.cs) Shipping hedefinde `EXTENDED_DEBUG_ENABLED=0` tanımlar. Yeni davranışları Shipping derlemesinin dışında tut. [Blueprint düğümleri](../Source/ExtendedDebug/Public/EDbgLibrary.h) yüklenebilmeli. Shipping ve `bEnabled=false` denemelerinde yeni kayıt, dosya, girdi dinleyicisi veya ağ isteği oluşmamalı.
- [Ayarlarda](../Source/ExtendedDebug/Public/EDbgSettings.h) bugün `bAllowRemoteCheats` varsayılan olarak açık. Herkese açık testlerde bunu kapat. Yeni uzak test eylemleri varsayılan olarak kapalı olsun. Sunucu, isteği gönderen oyuncunun ilgili denetleyicinin sahibi olduğunu, yetkisini, argüman sınırlarını ve istek sıklığını denetlesin. `ExecuteCheatHere` argümanlar için yalnızca sayıyı, `UnlockAchievement` ise yalnızca sonuç durumunu günlüğe yazıyor. Rapora yalnızca izin verilen alanları ekle.
- Başlangıç bütçesi olarak 2.048 olay veya 2 MiB ile sınırlı bir halka tampon ve seçili alanlar için saniyede beş örnek önerilir. Önce dolan sınırı uygula ve atılan olay sayısını göster. Kayıt kapalıyken ek örnekleme yapma. Yoğun sahnede açık ve kapalı ölçümlerinin kare süresiyle bellek farkını raporla.

### UE 5.6 ve 5.8 için ayrı ayrı doğrulanacaklar

| Ortam | Kabul koşulu |
|---|---|
| Editor | `Automation RunTests UnrealExtendedDebug` altında geçersiz dosya, eşzamanlı ve yinelenen onay, zaman aşımı, iptal ve kapanışı sına. Etkin profil için `Cheats`, `Watches`, `Input` ve `Scenario` testlerinin gerçekten çalıştığını doğrula. Kapalı profilde yalnızca `Automation RunTests UnrealExtendedDebug.Disabled` çalıştır. Etkin test profilinde çalıştırıcının oluştuğunu ve en az bir senaryonun tamamlandığını ayrıca doğrula. |
| PIE ve Development paketi | [Boş test dünyası](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Testing/EFTestHelpers.h) menü ve yükleme katmanını doğrulamaya yetmez. Gerçek görüntü alanında odak, ekran ve kapanışı sına. Kapı senaryosunu paketlenmiş oyunda menüden ve CI üzerinden aynı sonuçla tamamla. |
| Adanmış sunucu ve iki istemci | Ağ aşamasında yetkili yanıtı, reddedilen isteği ve bağlantı kopmasını ayır. Sunucu menüye veya çizim döngüsüne ihtiyaç duymamalı. |
| Shipping | Debug düğümleri içeren örnek Blueprint yüklenmeli. Senaryo parametresi verilse bile test başlamamalı, test haritası ve verileri paket dışında kalmalı. |
