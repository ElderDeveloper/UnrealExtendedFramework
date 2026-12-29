# Unreal Extended Debug geliştirme planı

## İlk hedef

Bir testçi, paketlenmiş Development sürümünde aynı kapıyı üç kez açmayı deneyip hangi denemede anahtarın tüketildiğini ve kapının kapalı kaldığını gösterebilmeli. Geliştirici, testçinin gönderdiği senaryoyu aynı başlangıç koşullarında yeniden çalıştırıp düzeltmeyi doğrulayabilmeli.

**İlk teslim**, tek oyunculu bir test haritasında çalışan otomatik senaryo, olay zaman çizelgesi ve yerel sonuç dosyasıdır. Bu üçü birlikte bir hatayı tekrar üretmeye ve sürekli entegrasyonda (CI) izlemeye yeter. Girdi kaydı, çok oyunculu inceleme ve görsel karşılaştırma sonraki aşamalarda, projenin ihtiyacına göre seçilebilir.

## Bugün hangi parçalar var?

[Eklenti tanımı](../UnrealExtendedDebug.uplugin) tek bir çalışma zamanı modülü içeriyor. Aşağıdaki öneriler `ExtendedDebug` içinde, mevcut Foundation bağımlılığıyla uygulanabilir. Projeye özgü eylemleri ve gözlemleri oyun kendi kodundan kaydeder.

| Alan | Mevcut davranış | Geliştirilecek bölüm |
|---|---|---|
| Test çalıştırma | [UEDbgSubsystem](../Source/ExtendedDebug/Private/EDbgSubsystem.cpp) her oyun örneğinde komutları kaydedip çalıştırıyor. | Adımları sıralama, sonuç bekleme, koşul doğrulama ve iptal |
| Canlı inceleme | [F10 menüsü](../Source/ExtendedDebug/Private/EDbgMenu.cpp) komutları, servis durumunu, son mesajları, analitik olaylarını ve izlenen değerleri gösteriyor. | Seçili nesnenin durum geçmişi ve aynı zaman çizelgesinde ilişkilendirilmiş olaylar |
| Girdi | `FEDbgInputProcessor` menü tuşunu ve oyun kumandası kısayolunu dinliyor. | Oyun eylemlerini kaydetme ve aynı oyuncu için yeniden oynatma |
| Ağ | [UEDbgCheatComponent](../Source/ExtendedDebug/Private/EDbgCheatComponent.cpp) uygun isteği oyuncunun denetleyicisi üzerinden sunucuya iletiyor. | Sunucu onayı, istemcide görülen sonuç ve aralarındaki gecikme |
| Doğrulama | [Otomasyon testleri](../Source/ExtendedDebug/Private/Tests/EDbgTests.cpp) komutları, argümanları, nesne ömrünü ve izlenen değerleri kapsıyor. | Oyun akışı, tekrar üretim, kayıt inceleme ve ekran görüntüsü testleri |

## Aşama 1 · Tekrarlanabilir oyun testi

### Testçinin izleyeceği akış

Önerilen **F10 → Senaryolar → Depo kapısı** akışında testçi haritayı, başlangıç durumunu ve tekrar sayısını görür. **Çalıştır** düğmesine bastığında menü kapanır. Aynı senaryo, CI tarafından kimliğiyle başlatılabilir. Aşağıdaki eylem ve alan adlarını örnek oyun sağlar.

| Adım | Yapılacak işlem | Beklenen gözlem |
|---|---|---|
| 1 | `L_DepotTest` haritasındaki geçici test profilini sıfırla. | Oyuncu kapının önünde, `KeyCount = 1` ve `Door.Open = false`. |
| 2 | `DepotDoor` için etkileşim sonucunu dinlemeye başla ve `Interact` eylemini bir kez çağır. | İki saniye içinde aynı oyuncu ve kapı için etkileşim tamamlanır. |
| 3 | Kapı ve envanter değerlerini birlikte kontrol et. | `Door.Open = true` ve `KeyCount = 0`. |
| 4 | Test profilini temizle ve aynı başlangıç değerleriyle tekrarla. | Üç deneme için ayrı sonuçlar ve her başarısız denemenin ilk sapma noktası kaydedilir. |

İkinci denemede etkileşim tamamlanmış ve anahtar tüketilmiş, fakat kapı kapalı kalmışsa rapor **2. deneme · 3. adım · Door.Open · beklenen true · gözlenen false** satırını gösterir. Geliştirici senaryo sürümünü ve başlangıç koşullarını doğrulayıp aynı denemeyi yeniden çalıştırır. Böylece etkileşim mesajının hiç ulaşmadığı bir hatayı kapının durum güncellemesindeki hatadan ayırabilir.

### Uygulama sırası

1. **Senaryo biçimini tanımla.** Sürümlü JSON belgesinde kimlik, harita, başlangıç profili, isteğe bağlı rastgelelik tohumu ve sıralı adımlar bulunsun. İlk sürümde hazırlık, eylem, olay bekleme ve değer karşılaştırması yeterli. [Foundation JSON yardımcıları](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Json/EFJsonTypes.h) ile belgeyi okuyup sürümü, boyutu, alan türlerini ve izin verilen eylemleri ilk adımdan önce doğrula. Dosyadan serbest konsol komutu, nesne yolu veya çalıştırılabilir kod kabul etme.
2. **Çalıştırıcıyı oyun örneğine bağla.** `UEDbgSubsystem` her oyun örneğinde bir etkin senaryo tutsun. Proje, adlarını açıkça kaydettiği test eylemlerini ve türü belli gözlem değerlerini sağlasın. Mevcut `RunCheat` yanıtı, özellikle ağ üzerinden gönderimde, yalnızca isteğin işlendiğini veya gönderildiğini gösterir. Başarı kararı gözlenen sonuca dayansın.
3. **Olayı kaçırmadan bekle.** [Foundation mesajları](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFMessageSubsystem.h) eşzamanlı iletilebildiği için dinleyiciyi eylemden önce bağla. Proje [FEFGameplayAction](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFGameplayAction.h) yayımlıyorsa kaynak, hedef ve sıra bilgisini doğrula. Önceki denemeden gecikmiş bildirimleri ayır. Bekleme sürelerini duraklatmadan ve `TimeDilation` değerinden etkilenmeyen monoton saatle ölç.
4. **Tek sonuç üret.** Başarı, koşul hatası, zaman aşımı, iptal ve hazırlık hatasını ayır. Harita beklenmedik biçimde değişirse denemeyi iptal et. Her çıkışta dinleyicileri kaldır, geçici profili temizle ve sonucu bir kez bildir. Temizlik başarısızsa sonraki tekrarı başlatma.

### Zaman çizelgesi ve hata raporu

Her olay için deneme kimliğini, sıra numarasını, başlangıçtan geçen süreyi, kareyi, ağ rolünü ve adım kimliğini tut. Eylem, onay ve değer değişimini ayrı satırlarda göster. İlk sapmayı seçince önceki ve sonraki olaylar aynı görünümde açılsın. İzlenen metinler tanı için kullanılabilir. Sayısal testler doğrudan türü belli değerleri okusun. Mevcut `DrawWatches` eski değerleri çizim sırasında temizlediğinden panel kapalıyken ve sunucuda gözlemin güncelliğini ayrıca denetle.

Önerilen yerel çıktı klasörü `Saved/ExtendedDebug/Runs/<RunId>/`. Burada senaryonun doğrulanmış kopyası, sürüm ve platform bilgisi, başlangıç koşulları, adım süreleri ve izin verilen son olaylar bulunsun. CI aynı sonuç dosyasını okusun. Geçersiz veya eksik raporu altyapı hatası kabul etsin. **İlk kabul testi**, örnek kapıdaki kasıtlı hatayı doğru adımda yakalamak ve düzeltilmiş sürümde üç temiz tekrarı tamamlamaktır.

## Aşama 2 · Girdi kaydı ve senaryo düzenleyicisi

Testçi kaydı F10 menüsünden açıkça başlatsın. Oyun, izin verilen eylem adını, yerel oyuncu numarasını, basma veya bırakma evresini ve gerekiyorsa eksen değerini bildirsin. Menü açıkken, metin alanında veya odak kaybında kaydı duraklat. Sohbeti, parolaları ve sistem genelindeki tuşları toplama. Yeniden oynatma aynı oyun eylemi işleyicisini kullansın. İptalde basılı kalan eylemleri bırak ve canlı denetimi oyuncuya geri ver.

**Senaryo düzenleyicisi** mevcut Slate menüsünde kayıt kırpma, adım sıralama, gözlem ekleme ve doğrulama sunabilir. Testçi uzun bir beklemeyi “kapı hazır olana kadar bekle” koşuluna çevirebilsin. Değişiklikleri yeni bir sürüme yaz. Uyumsuz eylem eşlemesini başlamadan bildir. Fizik ve kare süreleri farklılaşabildiği için 30 ve 60 FPS denemelerinde aynı oyun sonuçlarını ve ilk sapmayı karşılaştır.

## Aşama 3 · İhtiyaca göre inceleme araçları

- **Çalışma zamanı inceleyicisi.** Testçi seçtiği aktörün izin verilen alanlarını, son güncelleme zamanını ve değişimleri izleyebilsin. Salt okunur görünüm zayıf nesne başvuruları kullansın. Aktör yok olduğunda satırı geçersiz olarak işaretle. Tüm dünyayı her karede tarama.
- **Çok oyunculu hata ayıklama.** İstemci isteğini, yetkili sunucunun kararını ve istemcide görülen değişikliği aynı istek kimliğiyle eşleştir. Foundation mesajları oyun örneğine özeldir. Ağdaki gözlemleri proje kendi izinli kanalıyla aktarabilir veya test sonrasında ayrı raporlar birleştirilebilir. Makinelerin saat farkını hesaba kat. İki istemciyle gecikme, ret ve bağlantı kopmasını dene. Diğer oyuncunun özel verileri raporda görünmemeli.
- **Kayıt inceleyicisi.** Save kullanan proje [GetSlots](../../UnrealExtendedSave/Source/ExtendedSave/Public/ESaveSubsystem.h) üzerinden [şema sürümü, harita ve kayıt sırası](../../UnrealExtendedSave/Source/ExtendedSave/Public/ESaveTypes.h) gibi alanları sunabilir. İki test noktasının özetini karşılaştır. İnceleme sırasında yükleme, yazma, silme veya bulut eşitlemesi başlatma. Etkin kayıt ve dosya içerikleri değişmeden kalmalı.
- **Ekran görüntüsü karşılaştırması.** Kamerayı, çözünürlüğü, grafik ayarlarını ve hedef platformu sabitle. Görüntü yerleşince Debug katmanını gizle. Hareketli alanları maskeyle dışarıda bırak. Renk toleransını ve izin verilen farklı piksel oranını senaryoda sakla. Eşik aşılınca referansı, yeni görüntüyü ve fark görüntüsünü birlikte sun. Eksik referansı açıkça bildir. Yeni referans ancak inceleme sonrasında kabul edilsin.

## Diğer eklentilerle çalışma

### İkinci test örneği · Envanter yanıtı gelmiyor

[Framework planındaki](../../UnrealExtendedFramework/Docs/DevelopmentPlan.md) iki durumu ayrı senaryolarla sına. Oyun, [yükleme alt sisteminin](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingScreenSubsystem.h) sunduğu `HasLoadingScreenHolds()` ve `IsLoadingScreenVisible()` değerlerini Debug'a açsın. Test, tek bir bekleme isteğiyle ve temiz bir başlangıç durumuyla çalışsın.

1. **Aynı haritada bekleme.** Test profilinde Framework zaman aşımını bir saniyeye ayarla. `InventorySync` isteğini oluştur ve bırakma. Önce ekranın göründüğünü ve isteğin etkin olduğunu doğrula. İki saniyelik test süresi içinde ikisinin de kapandığını gözle. Deneme başarısız olursa son gözlemi kaydettikten sonra testin açtığı isteği temizle. Böylece Debug'ın temizlik işlemi hatayı gizleyemez.
2. **Harita geçişinde bekleme.** Bu denemeyi, çalıştırıcı beklenen harita değişimini desteklediğinde ekle. İzin verilen tek geçiş `L_Menu → L_Harbor` olsun. Yeni dünya yüklendiğinde gözlemleri tekrar bağla. Framework zaman aşımını harita yüklemesi bittikten sonra izle. Gecikmiş envanter yanıtının sonraki denemeyi tamamlamadığını doğrula.

Her iki denemede de kapanış kararını Framework verir. Proje etkin bir [PerfSentinel kaydına](../../UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinel/PerfSentinelTraceController.h) aynı deneme kimliğiyle `PerfSentinel.Bookmark` işaretleri ekleyebilir. [PerfSentinel planı](../../UnrealExtendedPerfSentinel/Docs/DevelopmentPlan.md) bu aralıkların kare süreleriyle nasıl karşılaştırılacağını açıklar.

### Rapor paylaşımı

Testçi paylaşılacak özeti ve görüntüleri önce yerelde gözden geçirir. [Atlassian hata bildirim penceresi](../../UnrealExtendedAtlassian/Source/UnrealExtendedAtlassianEditor/ExtendedAtlassianBugReportDialog.h) bulunan bir editörde seçilen bilgiler kullanıcının onayıyla paylaşılabilir. Bu eklentiler kapalıyken yerel test ve rapor akışı eksiksiz çalışmalıdır.

## Güvenlik, maliyet ve sürüm kabulü

- [Derleme kuralı](../Source/ExtendedDebug/ExtendedDebug.Build.cs) Shipping hedefinde `EXTENDED_DEBUG_ENABLED=0` tanımlar. Yeni davranışları bu koşulla derleme dışında tut. [Blueprint düğümleri](../Source/ExtendedDebug/Public/EDbgLibrary.h) yüklenebilmeli. Shipping ve `bEnabled=false` denemelerinde yeni kayıt, dosya, girdi dinleyicisi veya ağ isteği oluşmamalı.
- [Ayarlarda](../Source/ExtendedDebug/Public/EDbgSettings.h) bugün `bAllowRemoteCheats` varsayılan olarak açık. Herkese açık testlerde bunu kapat. Yeni uzak test eylemleri varsayılan olarak kapalı olsun. Sunucu, isteği gönderen oyuncunun ilgili denetleyicinin sahibi olduğunu, yetkisini, argüman sınırlarını ve istek sıklığını denetlesin. Mevcut komut günlükleri ham argüman içerebildiği için rapora yalnızca izin verilen alanları ekle.
- Başlangıç bütçesi olarak 2.048 olay veya 2 MiB ile sınırlı bir halka tampon ve seçili alanlar için saniyede beş örnek önerilir. Önce dolan sınırı uygula ve atılan olay sayısını göster. Kayıt kapalıyken ek örnekleme yapma. Yoğun sahnede açık ve kapalı ölçümlerinin kare süresiyle bellek farkını raporla.
- UE 5.6 ve 5.8 üzerinde `Automation RunTests UnrealExtendedDebug` kapsamını geçersiz dosya, eşzamanlı onay, zaman aşımı, iptal ve kapanışla genişlet. Editörde iki PIE örneğinin birbirini etkilemediğini ve paketlenmiş Development sürümünde aynı senaryonun çalıştığını doğrula. Seçilen ağ özelliklerini ayrıca ayrı sunucu ve iki istemciyle sınayıp raporları karşılaştır.
