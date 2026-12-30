# Unreal Extended Debug geliştirme planı

**Uygulama durumu.** Üç aşamanın araçları [ExtendedDebug](../Source/ExtendedDebug/) modülünde bulunuyor. [PlanTrial](../../Tests/PluginPlans/README.md) geçici bir test projesinde üç boş harita ve geçiş profili üretir. [Doğrulama kaydı](../../Tests/PluginPlans/Verification.md) her koşunun sonucunu ve kapsamını gösterir.

- [x] UE 5.6.1 ve 5.8.4 editörlerinde etkin ayarla 11 Debug testi, kapalı ayarla ayrı süreçte yalnızca `UnrealExtendedDebug.Disabled` geçti.
- [x] UE 5.8.4 Win64 Shipping denemesinde `Entry` ve altı denetim varlığını doğrula. Geliştirme haritaları pakete girmedi. Debug seçenekleriyle açılan oyunda yerel oyuncu ve gerçek viewport vardı. Yeni kullanıcı dizininde Debug ve PerfSentinel dosyası oluşmadı.
- [x] UE 5.6.1 ve 5.8.4 bağımsız editör oyunlarında ve Win64 Development paketlerinde ikinci denemedeki kasıtlı kapı hatası doğru gözlemde yakalandı. Ardından üç temiz deneme ve dört envanter senaryosu geçti. Yerel oyun ve varlık izleri aynı çalıştırma kimliğiyle doğrulandı.

## İlk teslim · Depo kapısındaki hatayı yeniden üretme

Testçi aynı başlangıç koşullarıyla kapıyı üç kez açmayı deniyor. İkinci denemede anahtar tüketilirken kapı kapalı kalıyor. Geliştirici, etkileşim sonucunun hiç ulaşmadığı bir sorunla kapının durumunu güncellemediği bir sorunu ayırabilmeli.

1. Debug ve Foundation açıkken tek oyunculu bir Development projesine `L_DepotTest` haritasını dahil et. Oyunu `L_DepotTest -EDbgDepotExample -EDbgDoorFault` seçenekleriyle başlat. [Örnek bağlayıcı](../Source/ExtendedDebug/Private/EDbgDepotExample.cpp) kapıyı ve envanteri bellekte temsil eder. Projenin gerçek kapısını sınamak için oyunun kendi eylemlerini bağla.
2. **F10 → Scenarios** içinde haritayı, geçici profili ve üç tekrarı kontrol et. **Run** menüyü kapatır. Sonuçları görmek için aynı sekmeyi yeniden aç. Menü kapalıyken Escape denemeyi iptal eder.
3. [Örnek dosyanın](../Tests/Fixtures/DepotDoor.json) ilk bloğu `ResetDepot` ile `KeyCount = 1` ve `Door.Open = false` koşullarını kurar. İkinci blok `Interact` eylemini çağırır, en çok iki saniye onay bekler ve `Door.Open = true` ile `KeyCount = 0` değerlerini birlikte denetler. Hazırlık ve temizlik işlemlerini çalıştırıcı her denemede ayrıca çağırır.
4. Raporda **2. deneme · 2. blok · Door.Open · beklenen true · gözlenen false** sapmasını ve aynı bloktaki doğru anahtar sayısını kontrol et. `-EDbgDoorFault` olmadan tekrar başlat. Üç deneme de geçmeli ve önceki sonuç korunmalı.

[Kurulum ve çalıştırma rehberi](Playtests.md) oyun koduna bağlantıyı, dosya biçimini ve komut satırını ayrıntılandırır. Üç aşamada da Debug eklentisinin Extended ailesinden tek zorunlu bağımlılığı Foundation'dır.

## Aşama 1 · Tekrarlanabilir oyun testi

### Senaryo sözleşmesi

[EDbgScenario::Validate ve Parse](../Source/ExtendedDebug/Public/EDbgScenario.h) oyun iş parçacığında [EFJson::ParseObject](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Json/EFJsonTypes.h) ile sürüm 1 belgesini ayrıştırır. Harita ve profil kimlikleri, eylemler, hedef haritalar ve türü belirli gözlemler projenin izin listesiyle eşleşir. Yerleşik komutlar, ek alanlar, yinelenen anahtarlar ve dışarıdan yol reddedilir. Girdideki isteğe bağlı `seed` bir int32 değeridir.

| Sınır | Değer |
|---|---|
| Senaryo girdisi | Bellekte 16.384 TCHAR, dosyada okumadan önce 16 KiB |
| Kimlik | En çok 64 karakter, ilk karakter ASCII harf, devamı harf, rakam veya alt çizgi. Gözlemlerde noktayla ayrılan parçalar kullanılabilir. |
| Tekrar ve blok | 1–10 deneme, 1–32 sıralı blok |
| Blok | 1–30.000 ms süre, 1–8 Boolean veya int32 gözlem |
| Zaman çizelgesi | Son 2.048 olay. Alan adları ve yapı boyutu sınırıyla olay verisi 2 MiB altında kalır. |
| Sonuç | En çok 4 MiB. İlk sapma ve her bloğun değerleri halka tamponun dışında tutulur. |

### Yaşam döngüsü ve gözlem

[UEDbgSubsystem](../Source/ExtendedDebug/Private/EDbgSubsystem.cpp) her oyun örneği (`GameInstance`) için bir [FEDbgPlaytest](../Source/ExtendedDebug/Public/EDbgPlaytest.h) oluşturur. `Configure` ile ömrü izlenecek nesneyi, geçici profilin hazırlığını ve temizliğini, eylemleri ve gözlemleri kaydet. Geçici profilde gerçek kayıtları, hesapları ve canlı servisleri kullanma. [Çalıştırıcı](../Source/ExtendedDebug/Private/EDbgPlaytest.cpp) eşzamanlı ikinci başlatmayı reddeder. Saat olarak `FPlatformTime::Seconds` kullanır. Dünyanın duraklatılması veya `TimeDilation` süre sınırını durdurmaz.

Eylem çağrılmadan önce her bloğa tek kullanımlık bir onay işlevi atanır. Proje, kendi dinleyicisini oyun eyleminden önce bağlar. Onayı değer olarak saklar ve dinleyiciyi kaldıran işlevi döndürür. [Foundation mesajları](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFMessageSubsystem.h) eşzamanlı veya iç içe gelebilir. Gözlemler eylem çağrısı döndükten sonra okunur. Geç veya yinelenen onaylar sonraki bloğu ilerletemez. `wait` açıkken gözlemler ilk süre sınırına kadar saniyede en çok beş kez kontrol edilir. Bilinmeyen değer rapora `null` olarak girer.

Projede [FEFGameplayAction](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFGameplayAction.h) kullanılıyorsa yetkili dünyada `IsValidForWorld`, `InteractionCompleted`, oyuncu, hedef ve istek kimliğini eşleştir. [Gameplay etkileşim bileşeni](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/InteractionSystem/EGInteractionSystemComponent.cpp) her zaman `PublisherId` ve `Sequence` sağlamayabilir. Eski yanıtı ayırt etmek için proje ayrıca çalıştırma, deneme ve blok kimliği taşımalıdır. Belirsiz bir sonucu onaylama.

Çalıştırıcı başarı, koşul uyuşmazlığı, ret, zaman aşımı, iptal ve altyapı hatalarını ayırır. Beklenmeyen dünya değişiminde veya eylem sahibinin kaybında çalışmayı durdurur. Temizlik başarısızsa sonraki deneme başlamaz. `OnFinished` kayıt sahibi geçerliyken nihai sonucu bir kez iletir. Kapanışta girişler serbest bırakılır ve dinleyiciler kaldırılır. Menüdeki izleme değerleri çizim yapılmadığında da okuma sırasında temizlenir. Yalnızca yazan sunucularda yazma işlemi saniyede en çok bir kez eski girdileri kaldırır.

### CI ve sonuçların güvenilirliği

[Dosya katmanı](../Source/ExtendedDebug/Private/EDbgRunFiles.cpp) kimliği sabit `Saved/ExtendedDebug/Scenarios/` dizininde çözer. Okuma, geçici dosya ve nihai dosya için tam yolları `EFJson::IsFileAccessAllowed` ile denetler. Her çalışma `Saved/ExtendedDebug/Runs/<RunId>/result.json` üretir. Rapor geçici dosya tamamlanınca yayımlanır. Platform, derleme, motor sürümü, doğrulanmış senaryo, tohum, sonuçlar ve zaman çizelgesi yer alır. Her olayda yerel sıra, deneme, blok, kare, geçen süre ve ağ rolü bulunur. Her denemenin ilk sapması ayrıca `attempts[].first_mismatch` alanına yazılır. Üst düzey `first_mismatch` tüm çalıştırmadaki ilk sapmayı saklar.

[CI aracı](../Scripts/run_playtest.py) oyun sürecine benzersiz kimlik verir ve dış süre sınırı uygular. Örnek komutu depo kökünden, gerçek çalıştırılabilir dosya ve o örneğin Saved diziniyle kullan.

```sh
python3 UnrealExtendedDebug/Scripts/run_playtest.py \
  --executable /build/TestGame --saved /test/Saved \
  --map L_DepotTest --scenario DepotDoor --depot-example --timeout 120
```

Çıkış kodu 0 aynı kimlik ve senaryoyla eksiksiz başarı, 1 koşul hatası, ret veya zaman aşımı, 2 altyapı hatasıdır. Kasıtlı hata için `--inject-door-fault` ekle. Kod 1 için ikinci denemenin ikinci bloğunda anahtar tükenirken kapının kapalı kalması ve diğer denemelerin geçmesi gerekir. Örnek kimliğiyle kaydedilmiş farklı bir senaryo varsa araç dosyayı değiştirmeden durur. Kullanıcıların paylaştığı yazılabilir dizinler yerine ayrı bir test profili kullan.

## Aşama 2 · Girdi kaydı ve senaryo düzenleyicisi

[Scenarios panelinde](../Source/ExtendedDebug/Private/EDbgScenarioPanel.cpp) **Load** ile kayıtlı sürümü aç veya yeni kimlikle **New** seç. Proje eylemini ekle, **Set check** ile gözlem ve beklenen değeri gir. Blokları taşı, izinli hedef haritayı seç, zaman aşımını ayarla ve **Wait on/off** ile tek kontrolü koşul bekleyişine dönüştür. **Validate** mevcut proje bağlarını kontrol eder. **Save copy** farklı ve kullanılmamış bir kimlikle yeni sürüm yazar.

[Girdi köprüsü](../Source/ExtendedDebug/Private/EDbgRecording.cpp) projenin `RouteInput` ile sunduğu eylemi, yerel oyuncuyu, basma veya bırakma evresini ve eksen değerini işler. Sohbet, parola veya sistem tuşları bu köprüye verilmemelidir. **Player** ile oyuncuyu seç, **Record** ile başlat. Menü, metin alanı veya odak kaybı kaydı duraklatır. **Stop**, **Trim first**, **Trim last**, **Save clip**, **Load clip** ve **Replay** ile kaydı düzenle ve aynı oyuncuda tekrarla. Sınırlar 2.048 örnek, beş dakika ve 512 KiB. Harita, profil ve eylem eşleme sürümü denetlenir. Basılı eylemler iptalde ve odak kaybında bırakılır.

Kumanda kısayolunun iki düğmesi aynı Slate kullanıcısına ait olmalıdır. Bölünmüş ekranda seçilen yerel oyuncuya odak aktarılır. İki PIE penceresinde ikinci pencereyi, bölünmüş ekranda ikinci kullanıcıyı seçerek diğer oyuncunun girdisinin değişmediğini sına. 30 ve 60 FPS denemelerinde hem eylem sırasını hem oyundaki ilk sapma noktasını karşılaştır.

## Aşama 3 · İnceleme araçları

[F10 → Inspect rehberi](Inspection.md) proje kodu ve kurulum örneklerini içerir.

| Araç | Uygulanan davranış | Oyunda doğrulanacak koşul |
|---|---|---|
| [Aktör inceleyici](../Source/ExtendedDebug/Private/EDbgInspect.cpp) | Onaylı aktörlerden seçim, zayıf başvuru, 5 Hz örnekleme ve değişim sayısı | Aktör yok edildiğinde satır geçersiz görünür ve ek okuma yapılmaz. |
| Çok oyunculu gözlem | Son 64 isteği kimlikle eşleştirme, sunucu kararı ve istemcideki sonuç | Gecikme, ret ve kopma iki istemcide ayrı görünür. Farklı süreçlerin saatleri birbirinden çıkarılmaz. |
| Kayıt karşılaştırması | İki anlık özette şema, isteğe bağlı dosya biçimi, harita ve kayıt sırası | [Save](../../UnrealExtendedSave/Source/ExtendedSave/Private/ESaveSubsystem.cpp) kullanan proje dizin bilgisini sunar. Yükleme, silme ve bulut işlemi başlamaz. |
| [Görüntü karşılaştırması](../Source/ExtendedDebug/Private/EDbgVisual.cpp) | Maske, RGB toleransı, farklı piksel oranı ve yerel inceleme | Sabit kamera, çözünürlük, platform ve grafik ayarlarını proje doğrular. Başka bir çekim veya performans kaydıyla çakışma önlenir. Yeni referans incelemeden sonra onaylanır. |

## Diğer eklentilerle çalışma

[Framework planındaki](../../UnrealExtendedFramework/Docs/DevelopmentPlan.md) örnekleri [proje bağlayıcısıyla](../Tests/Integration/ExtendedInventoryTest.h) sına. [InventorySameMap](../Tests/Fixtures/InventorySameMap.json) aynı dünyadaki `InventorySync` bekleyişini, [InventoryHoldLifecycle](../Tests/Fixtures/InventoryHoldLifecycle.json) erken bırakma ve duraklatılmış oyunda süre dolumunu, [InventoryMenu](../Tests/Fixtures/InventoryMenu.json) menünün açılıp kapanmasının beklemeyi bozmadığını kontrol eder. [InventoryHarbor](../Tests/Fixtures/InventoryHarbor.json) 0,4 saniye sonra `L_Menu → L_Harbor` geçişini başlatır. `arrival_map` ve `OnArrival` eşleşen oyun örneğinin yükleme olayını bekler. Bir saniyelik süre burada varıştan itibaren Framework’ün kendi `ReadinessStartedAtSeconds` değeriyle ölçülür. [PlanTrial komutu](../../Tests/PluginPlans/README.md) bu denemeyi isteğe bağlı olarak aynı `RunId` ile kaydeder. Erken kapanışı, son engel adını ve Framework zaman aşımı sonucunu ayrı doğrula.

[PerfSentinel](../../UnrealExtendedPerfSentinel/Docs/DevelopmentPlan.md) kullanan proje aynı `RunId` ve gerektiğinde `OccurrenceId` değerlerini sağlayabilir. Örnek işaret `I1_A1_T7_HarborMapLoaded` birinci oyun örneği, ilk deneme ve 7 numaralı geçişi tanımlar. Performans kaydını görsel karşılaştırmadan ayrı çalıştır.

[Foundation analitik geçmişi](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp) ve ham komut argümanları rapora eklenmez. [Atlassian penceresine](../../UnrealExtendedAtlassian/Source/UnrealExtendedAtlassianEditor/ExtendedAtlassianBugReportDialog.cpp) aktarım isteğe bağlı ve elle yapılır. Ekran görüntüsüyle günlük sonunu gözden geçir ve gönderimi testçiye bırak.

## Güvenlik ve sürüm kabulü

[Derleme kuralı](../Source/ExtendedDebug/ExtendedDebug.Build.cs) Shipping hedefinde `EXTENDED_DEBUG_ENABLED=0` tanımlar. Test haritalarını, örnek JSON dosyalarını ve test bağlayıcısını yalnızca Development profiline koy. Yeni uzaktan eylem çağrısı eklenmedi. [Mevcut uzak komutlar](../Source/ExtendedDebug/Public/EDbgSettings.h) için `bAllowRemoteCheats` varsayılan olarak açıktır. Herkese açık testlerde kapat. Oyun kendi ağ kanalını kullanıyorsa sahiplik, yetki, boyut ve sıklık denetimlerini sunucuda uygula.

Aşağıdaki motor kontrollerini UE 5.6 ve 5.8 için ayrı çalıştır. Depo dışındaki gerçek oyun doğrulaması tamamlanmadan platform kabulü verme.

| Ortam | Kabul koşulu |
|---|---|
| Çevrimdışı | [12 test geçti](../../Tests/PluginPlans/Verification.md). Rapor doğrulama, sahte başarı, eski kimlik, çökme, süre aşımı ve açıkça seçilen D3D11 yolları sınandı. |
| Editor | Etkin ayarla `Automation RunTests UnrealExtendedDebug` çalıştır. [Çalıştırıcı ve kayıt testleri](../Source/ExtendedDebug/Private/Tests/EDbgPlaytestTests.cpp) ile [inceleme testlerini](../Source/ExtendedDebug/Private/Tests/EDbgInspectTests.cpp) sonuçlarda ara. Kapalı profilde yalnızca `UnrealExtendedDebug.Disabled` çalıştır. |
| PIE ve Development | Gerçek viewport, profil temizliği, iki kullanıcı, farklı kare hızları ve yazma reddini dene. Aynı depo senaryosunda menü ve CI sonuçlarını karşılaştır. |
| Sunucu ve iki istemci | Başka oyuncunun bilgisinin taşınmadığını, ret ve kopma durumlarını ve çizimsiz zaman aşımını doğrula. |
| Maliyet | Yoğun sahnede kapalı ve açık araçların kare süresiyle bellek farkını ölç. Halka tampon taşınca ilk sapma korunmalı. |
| Shipping | Debug Blueprint düğümleri yüklenmeli. Başlatma seçeneği verilse bile kayıt, girdi dinleyicisi, senaryo, dosya veya ağ isteği oluşmamalı. |
