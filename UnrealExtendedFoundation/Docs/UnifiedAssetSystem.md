# Foundation içinde birleşik asset sistemi

**Durum** · Foundation 1.14 ve PerfSentinel 2.0 için kod geçişi uygulandı. Unreal derleme ve yayın doğrulaması bekliyor.

[Kullanım ve paketleme](AssetManagement.md) · [Çağrı envanteri](AssetCallers.md) · [Blueprint geçişi](../../UnrealExtendedPerfSentinel/Docs/AssetMigration.md) · [Doğrulama](../../Tests/PluginPlans/README.md)

[Uygulama görevleri](#uygulama-plani) · [PerfSentinel temizliği](#perfsentinel-temizligi) · [Yayın koşulları](#yayin-kosullari)

**Dayanak** · [Foundation 1.11.0, `3defe529`](https://github.com/ElderDeveloper/UnrealExtendedFramework/tree/3defe5293db19bda53358a880eca5d6757a46e0f/UnrealExtendedFoundation)

**Hedef** · UE 5.6 ve 5.8 · Editor, paketli Development ve Shipping

## 1. Tasarım kararı

Foundation, bir varlığın istenmesinden paketleme sonucunun incelenmesine kadar bütün akışın sahibi olacak. Geliştirici oyun kodunda **tek yükleme hizmeti**, editörde **tek Asset Inspector**, otomasyonda **tek rapor** kullanacak. Asset Intelligence, Inspector içindeki analiz özelliklerinin adı olacak. Ayrı eklenti, ikinci bir yükleme kuyruğu veya yeni bir proje `UAssetManager` sınıfı gerekmeyecek.

**Tek sahip Foundation.** Varlık ayarları, yükleme ölçümleri, paket envanteri, bağımlılık grafiği, boyut karşılaştırması, bütçe kuralları ve bulgular Foundation’da tanımlanır. PerfSentinel performans kaydındaki bir zaman aralığından Foundation’a geçiş sunar. Kendi asset ekranı, sorgu dizini, karşılaştırma betiği veya yedek analiz yolu kalmaz.

Örneğin bir geliştirici son derlemede menünün neden büyüdüğünü araştırıyor. **Extended Framework → Foundation → Asset Inspector** üzerinden iki derlemeyi seçiyor. Boyutu artan pakete tıkladığında aynı ayrıntı panelinde şu bilgileri görüyor.

| Soru | Örnek yanıt | Dayanak |
|---|---|---|
| Ne büyüdü? | `/Game/UI/T_Menu` 16 MiB’dan 80 MiB’a çıktı. | İki uyumlu derlemenin sıkıştırılmamış paket ölçümleri |
| Hangi içerik bu pakete ulaşıyor? | `L_Menu → WBP_Menu → T_Menu` ve `L_Harbor → WBP_Map → T_Menu` | İki ayrı referans zinciri |
| Hangi parçalara girdi? | Chunk 0 ve 2. Toplam artış 64 MiB. | Paket envanteri ve parça üyelikleri |
| Oyunda kullanıldı mı? | Seçilen Development koşusunda `UI.Menu` grubunda başarıyla çözüldü. | Koşu ve istek kaydı |
| Menü bağlantısını kaldırırsam ne değişir? | Menüden bu pakete giden yol kapanır. Harbor hâlâ kullanır. | Grafikte sanal bağlantı kaldırma |

Bu örnekteki veriler temsilidir. Menüden erişilen içeriğin azalması, dağıtım boyutunun da azalacağını garanti etmez. Önerilen değişiklikten sonra yeni bir paket alıp aynı ölçümü tekrarlamak gerekir.

## 2. Sorumluluklar nasıl birleşiyor?

[Mevcut kullanım kılavuzu](AssetManagement.md) çalışan API’leri, [çağrı envanteri](AssetCallers.md) eklentilerin yükleme yöntemlerini anlatıyor. Bu belge kararları, geçiş kapsamını ve yayın kontrollerini kaydeder.

| Geçiş öncesindeki bileşen | Birleşik sistemdeki görevi |
|---|---|
| [`EFAssets` yardımcıları](../Source/ExtendedFoundation/Public/Assets/EFAssetLoading.h) | Hazır nesne çözümleme ve oyun örneği gerektirmeyen eski çağrılar için uyumluluk katmanı. |
| [`UEFAssetLoadSubsystem`](../Source/ExtendedFoundation/Public/Assets/EFAssetLoadSubsystem.h) ve **Load Asset Group** | Yeni sahipli C++ ve Blueprint isteklerinin tek giriş noktası. İptal, öncelik, süre sınırı ve kullanım hakkı burada yönetilir. |
| [Asset Inspector](../Source/ExtendedFoundationEditor/Private/Assets/EFAssetInspector.cpp) ve [`EFAssetAudit`](../Source/ExtendedFoundationEditor/Private/Assets/EFAssetAudit.cpp) | Aynı paket kaydını kullanan canlı izleme ve bağımlılık görünümleri. Editör ile komut satırı aynı analizi çalıştırır. |
| PerfSentinel’in cook aracı ve paket tabloları | Karşılaştırma ve ilgili testler Foundation’a taşınır. Eski komutlar, paket tabloları ve dağıtılan betik PerfSentinel’den kaldırılır. |
| [PerfSentinel](../../UnrealExtendedPerfSentinel/README.md) yükleme ölçümleri | İstek, kuyruk ve lease ölçümlerini Foundation üretir. PerfSentinel genel performans zaman çizelgesini ve Inspector’a geçişi sağlar. |
| [Debug oyun denemeleri](../../UnrealExtendedDebug/Docs/Playtests.md) | İzin verilen oyun örneğinin Foundation olaylarını koşuyla ilişkilendirir. Kaydı Foundation’a aktarır. |
| [SQL](../../UnrealExtendedSQL/Source/ExtendedSQLEditor/Private/ExtendedSQLEditorModule.cpp), [Meta](../../UnrealExtendedMeta/Source/ExtendedMetaEditor/Private/ExtendedMetaEditor.cpp) ve proje kodu | Dinamik kökleri ve kapsam eksiklerini mevcut [`OnGatherSources()`](../Source/ExtendedFoundationEditor/Public/Assets/EFAssetAuditSources.h) ile bildirir. |

### Tek sistemin modül sınırları

```mermaid
flowchart TD
    subgraph Foundation["UnrealExtendedFoundation"]
        Runtime["ExtendedFoundation · yükleme ve kullanım ömrü"] --> Stream["Ortak FStreamableManager"]
        Runtime -->|Geliştirme olayları| Metrics["İstek, kuyruk ve lease ölçümleri"]
        Metrics --> Analysis["Ortak paket kaydı ve analiz"]
        Compare["Tek boyut karşılaştırıcısı"] --> Analysis
        Profile["Tek hedef profili"] --> Analysis
        Analysis --> Inspector["Asset Inspector"]
        Analysis --> CLI["EFAssetAudit"]
        Analysis --> Report["Extended.AssetReport.1"]
    end
    Game["C++ ve Blueprint"] --> Runtime
    Registry["Asset Registry ve Asset Manager"] --> Analysis
    Providers["SQL, Meta ve proje kökleri"] --> Analysis
    Build["Cook ve dağıtım envanteri"] --> Analysis
    Debug["Debug oyun denemeleri"] -->|Koşu izi| Analysis
    Perf["PerfSentinel · performans zaman çizelgesi"] -->|Koşu ve zaman seçimi| Inspector
    Report --> CI["CI denetimi"]
```

- **ExtendedFoundation** istekleri, kullanım ömrünü ve geliştirme ölçümlerini yönetir. Oyun kodu editör modüllerine, Python’a veya paket raporuna bağlanmaz.
- **ExtendedFoundationEditor** kaynakları birleştirir ve kuralları değerlendirir. Slate ile commandlet aynı sorguyu ve rapor üreticisini çağırır. Tarama açık kullanıcı eylemiyle veya CI adımıyla başlar.
- **Foundation içindeki çevrimdışı araç** iki derlemenin paketlerini karşılaştırır. Editör ve CI aynı kodu çağırır. Foundation tek başına çalışır. PerfSentinel, Debug, SQL ve Meta kendi entegrasyonlarını Foundation’ın yayımladığı arayüzler üzerinden kurar.

## 3. Oyun tarafında tek yükleme akışı

Yeni bir panel veya bileşen, sahipli işi `RequestAssets(Owner, Items, Options, OnComplete)` ile başlatır. Blueprint’te aynı sözleşme **Load Asset Group** ile sunulur. Bir istek kimliği bekleyen işi, bir *lease* ise teslim alınan varlıkları bellekte tutma hakkını temsil eder.

| Olay | Beklenen davranış |
|---|---|
| İstek kabul edildi | Kimlik hemen döner. Hazır nesne ve boş grup dahil, sonuç sonraki oyun iş parçacığı turunda gelir. Geçersiz istek kimlik üretmez ve geri çağrı çalıştırmaz. |
| Aynı yol bir grupta tekrarlandı | Giriş sırası ve satır bazlı tür kontrolü korunur. Aynı yol için yinelenen yükleme başlatılmaz. |
| Zorunlu satır başarısız oldu | Grup başarısız olur. Kısmi başarı için lease verilmez. İsteğe bağlı eksikler ayrıca gösterilir. |
| Panel kapandı veya seçim değişti | Bekleyen iş `CancelRequest` ile iptal edilir. Önceki isteğin geç yanıtı yeni seçimi değiştiremez. Teslim edilmiş lease `ReleaseLease` ile bırakılır. |
| İki panel aynı nesneyi kullanıyor | Her başarılı grup kendi lease’ini tutar. Birinin kapanması diğerini etkilemez. Aynı lease’in kopyaları tek hak sayılır. |
| Harita veya PIE oturumu değişti | `World` kapsamı kapanır. `GameInstance` kapsamı ancak sahibi yaşıyorsa devam eder. Başka bir oyun örneğinin kimlikleri kabul edilmez. |

[Ortak yükleme kodu](../Source/ExtendedFoundation/Private/Assets/EFAssetLoading.cpp) ve [takipli yükleyici](../Source/ExtendedFoundation/Private/Assets/EFAssetLoadSubsystem.cpp) zaten `EFAssetLoadingPrivate::Submit` üzerinden aynı motor yöneticisine ulaşır. Geçişte bu yol korunur.

- `EFAssets::Preload` ham handle döndürmeye ve boş listede geri çağrıyı aynı çağrı içinde çalıştırmaya devam eder. Bu davranışa güvenen kod sessizce takipli API’ye yönlendirilmez.
- `TryResolve` diske gitmez. `Resolve` ile yapılan senkron yüklemeler geliştirme derlemelerinde görünür. Sahibi bilinmeyen süreç çağrıları rastgele bir PIE oturumuna yazılmaz.
- [Loading](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingTransitions.cpp) ve [Placement](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementSessionComponent.cpp) ilk geçiş örnekleridir. Mevcut `bUseTrackedAssetLoading` ve `bTrackPreviewAssets` ayarları ayrı ayrı doğrulanır. Zorunlu içerik ve ertelenebilir görseller farklı gruplarda kalır.
- [SQL çözümleyicisi](../../UnrealExtendedSQL/Source/ExtendedSQL/Private/ESQLAssets.cpp) alan ayrıştırma, satır sırası, kapsam, pin ve LRU politikasını korur. Önbellekte bulunmayan yollar Foundation üzerinden yüklenir. Takipli yola geçerken SQL kendi güçlü referansını almadan geçici lease bırakılmaz. Kısmi başarıda geçerli nesneler tek tek tutulur. Hazır sonuçta eşzamanlı geri çağrı ve `Ticket=0` davranışı korunur.

Doğrudan motor çağrıları da geçiş envanterine girer. [Montaj yükleyicisi](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Animation/Montage/EGAsyncAction_PlayMontage.cpp) geç gelen sonucun iptal edilen animasyonu başlatmadığını doğrulamalı. [Satranç masası](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Minigames/Chess/Table/EGChessTableActor.cpp) görsel ve etkileşim gruplarını bağımsız iptal edebilmeli. [Animation sayfalarının](../../UnrealExtendedAnimation/Source/ExtendedAnimation/Private/Motion/EAnimPages.cpp) yenileme politikası tüketicide kalır. [Meta kataloğu](../../UnrealExtendedMeta/Source/ExtendedMeta/Private/EMetaCatalog.cpp) takipli API kullanımı için mevcut bir örnektir.

## 4. Ortak paket kaydı

Inspector’daki bütün görünümler aynı seçimi ve filtreleri paylaşır. Temel anahtar uzun paket adıdır. Örneğin `/Game/UI/WBP_Menu.WBP_Menu_C` isteği `/Game/UI/WBP_Menu` paketine bağlanır. Özgün nesne yolu, sınıf işareti ve beklenen tür istek satırında korunur. Bir pakette birden fazla nesne olabilir.

| Kayıt | Kimlik ve saklanan bilgiler |
|---|---|
| Paket | Uzun paket adı, görünen yazım, sınıflar, kaynak kökler ve kanıtların hangi taramadan geldiği |
| Bağlantı | Kaynak paket, hedef paket, `Hard`, `Soft` veya `Manage`, varsa oyun/editör kapsamı ve kanıt kaynağı |
| Derleme | Derleme kimliği, kaynak revizyonu, motor sürümü, platform, Development/Shipping, paketleme, sıkıştırma, dağıtım ve DLC kapsamı |
| Paket ölçümü | Derleme kimliği ve paket adı, cook kaydı, dağıtımda bulunma durumu, ölçülen baytlar, chunk kimlikleri ve ölçüm kaynağı |
| Kullanım | Koşu, oturum, istek, satır ve varsa lease kimliği, grup, aşama, sonuç ve süre. Canlı nesne referansı rapora girmez. |
| Kapsam | Etkin ve beklenen kaynaklar, aday filtresi, tarama sınırları, eksik kataloglar, kayıp olaylar ve eşleştirilemeyen paketler |
| Bulgu | Sabit kural kodu, önem, paket, ilgili kanıtlar, gerekçe, önerilen işlem ve doğrulama adımı |

Paket adları karşılaştırılırken büyük ve küçük harf ayrımı yapılmaz. Aynı derlemede aynı paket için çelişen boyut ölçümleri içe aktarma hatasıdır. Her derlemenin değerleri ayrı tutulur. İki PIE oturumunda `requestId=12` görülürse bunlar ayrı isteklerdir. Derleme kimliği bilinmeyen bir oyun izi kendi başına incelenebilir, ancak seçili derlemeye otomatik bağlanmaz.

## 5. Referans, paketleme ve kullanım nasıl ilişkilendirilir?

### Bağımlılık grafiği

[Mevcut tarama](../Source/ExtendedFoundationEditor/Private/Assets/EFAssetAuditGraph.cpp) her paket için ilk bulunan en kısa yolu saklar. Yeni sürüm, ziyaret edilen bir paketi tekrar genişletmeden **ona gelen diğer bağlantıları da** kaydeder. Bu sayede ortak içerik ve ters referanslar görülebilir.

1. Başlangıç haritalarını, açıkça belirtilen kökleri, Asset Manager kurallarını ve seçilen sağlayıcıları kaynak bilgileriyle topla. Bir kökün bu hedefte zorunlu olup olmadığını ayrıca kaydet.
2. Asset Registry üzerinden ileri ve ters bağlantı dizinlerini oluştur. `Manage` ilişkileri için birincil varlık kimliklerini de çöz. Editöre özgü bağlantılar ile oyun bağlantılarını ayır. Ayrım yapılamıyorsa kapsamı bilinmiyor olarak bırak.
3. Kısa açıklama için çok kaynaklı genişlik öncelikli aramayı koru. Bir kökün maliyetini hesaplarken o kökten erişilen benzersiz paket kümesini kullan. Döngüleri güçlü bağlı bileşenler üzerinden göster. Aynı paketi bir döngü veya iki ayrı yol nedeniyle iki kez toplama.
4. **Bu bağlantı kaldırılırsa** eyleminde seçilen kenarı yalnızca bellekteki grafikten çıkar. Seçili kökün ve tüm köklerin erişim kümelerini ayrı ayrı yeniden hesapla. Sonuçta ortak kalan paketleri, ölçülebilen farkı ve boyutu bilinmeyen paket sayısını göster.

`Hard` yolu, `Soft` olasılığı ve `Manage` kuralı ayrı filtrelenir. Bir referans zinciri editördeki erişimi açıklar. Paketin gerçekten dağıtıma girdiğini göstermek için aynı derlemenin envanteri gerekir. Cooker dahil etme nedenini kaydetmediyse Inspector bunu **olası yol** olarak gösterir.

### Cook ve dağıtım envanteri

[Mevcut v1 manifest biçimi](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/3defe5293db19bda53358a880eca5d6757a46e0f/UnrealExtendedPerfSentinel/Docs/CookManifest.md) harici bir üretici bekliyor. Foundation [envanter üreticisini](../Scripts/ef_asset_inventory.py) ve [v1 ile v2 karşılaştırmasını](../Scripts/ef_asset_cook.py) içerir.

1. Paketleme tamamlandığında o derlemeye ait cook kayıtlarını ve varsa `DevelopmentAssetRegistry.bin` verisini al. Paket adlarını, ölçülen boyutları ve kaynak bilgilerini çıkar.
2. Dağıtıma hazırlanan dosya listesini ve hedefe uygun Pak veya IoStore envanterini oku. IoStore paket kimliklerini aynı derlemenin kayıtlarıyla eşleştir. Çözülemeyen kimlikleri ve okunamayan kapsayıcıları kapsam eksiği olarak bildir.
3. Cook edilmiş içerik ile son dağıtımda doğrulanmış içeriği ayrı alanlarda tut. Yalnızca bir `.pak` veya `.ucas` dosyasının bulunması içerik düzeyinde doğrulama sağlamaz.
4. Çıktıyı ortak paket kaydıyla birleştir. Mevcut v1 manifesti `bytes` alanını zorunlu tutar. Ölçüm eksikse birleşik raporda değeri `null` bırak. v1 dosyası isteyen kullanıcıya hangi paketlerin boyutunun eksik olduğunu bildir ve dışa aktarımı durdur.

**Boyut hesabı.** Bir paket her üye olduğu chunk’ta bir kez, genel toplamda bir kez sayılır. Birden fazla chunk’a üyelik fiziksel kopya kanıtı sayılmaz. Eksik sıkıştırılmış boyut ilgili toplamı ve farkı bilinmeyen yapar. Bilinen alt toplam ve eksik paket sayısı ayrıca gösterilir. Dosya boyutu, sıkıştırılmış boyut, bellekte tutma tahmini ve Insights’ın ölçtüğü serileştirme baytları farklı sütunlardır.

**Derleme karşılaştırması.** Platform, yapılandırma, paketleme türü, sıkıştırma ayarları ve dağıtım kapsamı eşleşmelidir. Motor veya ölçüm yöntemi değiştiğinde uyumluluk doğrulanana kadar bütçe kararı verilmez. Karşılaştırmada eklenen, çıkarılan, büyüyen, küçülen ve yalnızca chunk değiştiren paketler ayrı görünür. İlk çalıştırmada envanter üretilir, geçmişe göre fark boş kalır.

Grafikle envanter aynı derlemeye ait olmalı. Örneğin eski bir Shipping paketini güncel editör grafiğiyle açan kullanıcı iki kaynağı ayrı ayrı inceleyebilir. Inspector eski paketin neden dağıtıma girdiğini güncel grafik üzerinden kesinleştirmez. Bu yüzden CI her derlemenin grafiğini ve envanterini aynı derleme kimliğiyle saklar.

### Çalışma anından gelen kanıtlar

[`EFAssets::OnAssetEvent`](../Source/ExtendedFoundation/Public/Assets/EFAssetDiagnostics.h) mevcut olay kaynağıdır. Bir isteğin gönderilmesi, nesnenin başarıyla çözülmesi ve lease’in bırakılması ayrı olaylardır. Son lease’in bırakılması, motorun belleği hemen geri aldığını göstermez.

Geçmiş sınırına ulaşılması, `droppedEvents`, `omittedItems` ve kaydı alınmamış senaryolar görünür olmalı. Oyun izinde varlığın görülmemesi tek başına temizleme önerisi üretemez. Shipping’de ayrıntılı izleme kapalı kalır. Shipping paketinin envanteri paketleme sonrasında incelenebilir.

## 6. Tek pencere, ortak karar kuralları

[Asset Inspector](../Source/ExtendedFoundationEditor/Private/Assets/EFAssetInspector.cpp) içinde üst çubukta hedef profil, derleme, karşılaştırma derlemesi ve varsa oyun koşusu seçilir. Solda filtrelenebilir paket listesi, sağda seçili paketin ayrıntıları yer alır. Görünüm değiştirildiğinde paket seçimi korunur.

| Görünüm | Kullanıcının yapacağı işlem |
|---|---|
| Genel bakış | Toplamı, artışı, eksik ölçümleri ve öncelikli bulguları gör. Bir sayıya tıklayarak ilgili paketleri filtrele. |
| Paketler | Paket türü, boyut, chunk ve köke göre sırala. Seçili paketi Content Browser’da göster. |
| Bağımlılıklar | Pakete ulaşan kökleri ve paketin eriştiği içeriği incele. Bağlantı kaldırma etkisini önizle. |
| Canlı kullanım | Mevcut Requests, Live leases ve Sync loads görünümlerinden aynı pakete geç. |
| Karşılaştırma | Önceki derlemeden gelen farkı ve varsa değişen referans yollarını birlikte incele. |
| Bulgular | Kanıtı, belirsizliği, önerilen düzeltmeyi ve yeniden doğrulama adımını aç. Temizlik adaylarını burada filtrele. |

### Yanlış uyarıları önleyen kurallar

| Bulgu | Gerekli kanıt | Varsayılan işlem |
|---|---|---|
| Zorunlu paket eksik | Hedef profil paketi açıkça zorunlu kılıyor ve eksiksiz dağıtım envanterinde bulunmuyor. | Hata. Cook kuralını ve dağıtım adımını incele. |
| Paketin kaynağı açıklanamadı | Dağıtımda var, kapsamı doğrulanmış taramada kök yolu bulunamadı. | Dinamik yükleme, paketleme ayarları ve eklenti köklerini incele. |
| Ağır bağımlılık | Seçili kökten erişilen benzersiz ve ölçülmüş paketler tanımlı bütçeyi aşıyor. | En pahalı zincirleri ve ortak paketleri göster. |
| Geliştirme içeriği dağıtımda | Shipping envanterinde profilin açıkça yasakladığı paket var. | Hata. Kaynak kuralı veya bağlantıyı göster. |
| Temizlik adayı | Kaynak envanterinde var. İlgili hedeflerde tam taramayla yol bulunamadı, dağıtımlarda yok, bilinen kullanım kanıtı yok. | Yalnızca insan incelemesine sun. Otomatik silme veya taşıma yok. |
| Kapsam eksik | Eksik sağlayıcı, bağlı olmayan DLC, tamamlanmamış indeks, kesilmiş tarama veya eşleşmeyen derleme var. | Etkilenen olumsuz çıkarımı durdur. Doğrulanmış olumlu bulguları koru. |

**Önemli ayrım.** Mevcut `-Candidates` yalnız seçilen paketlerin satırlarını döndürebilir. Eski bir raporda satırı bulunmayan paket için sonuç bilinmiyor kalır. `-Manager` ve `-Providers` kullanılmadığında bugünkü tarayıcı bunu not olarak kaydedebilir. Yeni profil, beklenen her kaynağın gerçekten çalışıp çalışmadığını ayrıca denetler. SQL gibi harici araç başlatabilen sağlayıcılar yalnız açık seçimle ve güvenilen yapılandırmayla çalışır.

## 7. Rapor ve otomasyon sözleşmesi

Yeni raporun şeması **`Extended.AssetReport.1`**. Inspector ve [`EFAssetAudit` commandlet’i](../Source/ExtendedFoundationEditor/Private/Assets/EFAssetAuditCommandlet.cpp) aynı analiz işlevini çağırır. Tek bir yerel JSON raporu tam sonuçları içerir. Foundation’ın HTML özeti bu rapordan üretilir. PerfSentinel kendi performans raporunda yalnızca Foundation kaydına geçiş için gereken kimlikleri tutar.

| Bölüm | İçerik |
|---|---|
| `context`, `coverage` | Hedef, derleme kimlikleri, profil sürümü, ölçüm kaynakları, uygulanan sınırlar ve eksikler |
| `roots`, `packages`, `edges` | Kaynak etiketleri ve zorunluluk, benzersiz paketler, tür bilgili yönlü bağlantılar |
| `usage`, `comparison` | Koşu özeti, istek kanıtları, paket ve chunk farkları |
| `findings` | Kural kodu, karar, ilgili paketler, kanıta giden kimlikler ve sonraki kontrol |

Eski `Extended.Assets.1` olay dosyası, `Extended.AssetAudit.1` bağımlılık raporu ve cook manifest v1 okunmaya devam eder. Eski rapordaki `chain` metninden eksiksiz grafik üretilmez. Yeni raporda paketler ve bağlantılar kararlı sırada yazılır. Dosya sınırı aşılırsa yarım rapor başarıyla tamamlanmış gibi yayımlanmaz.

### PerfSentinel ile sınır

| Kullanıcı neyi araştırıyor? | Tek yetkili yer |
|---|---|
| Hangi kare takıldı, hangi iş parçacığı ne kadar çalıştı, I/O ne kadar sürdü? | PerfSentinel. Genel zamanlama, bellek, streaming ve derleme kuyruğu ölçümleri burada kalır. |
| O sırada hangi varlık istendi, hangi paketler yüklendi, ne kadar veri işlendi? | Foundation. İstek ve paket eşleşmesini, eksik ölçümleri ve paket bazlı maliyetleri Asset Inspector gösterir. |
| Paket neden dağıtımda, hangi chunk’ta, önceki derlemeye göre ne değişti? | Foundation. Aynı analiz sonucu Inspector, komut satırı ve CI’da kullanılır. |

**Geçiş örneği.** PerfSentinel’de bir takılma seçildiğinde **Foundation Asset Inspector’da incele** eylemi editörün ortak açma arayüzüne derleme, koşu, oturum, süreç ve zaman aralığını iletir. Foundation aynı saat kaynağını ve tekil kaydı doğrular. Doğrulanmış bir istek kimliği varsa ilgili satıra gider. Yalnızca zaman aralığı eşleşiyorsa o aralıktaki istekleri gösterir. Aynı anda gerçekleşen olaylar arasında doğrudan neden ilişkisi varsayılmaz.

Kayıt eksikse, birden çok kayıt eşleşiyorsa veya şema desteklenmiyorsa Foundation gerekçeyi gösterir. Önceki seçimin ayrıntılarını temizler. PerfSentinel yerel tarama başlatmaz. Foundation’ın editör arayüzü bulunmadığında geçiş devre dışı kalır ve performans kaydı incelenebilir.

**Araç geçişi.** Mevcut Python karşılaştırma kodunun ve testlerinin tek kopyası Foundation’da tutulur. Editör ve CI aynı karşılaştırıcıyı çağırır. Python bulunamazsa yeni karşılaştırma üretilemez. Hazır raporlar yine açılır. V1 girdilerinde hedef bilgisi eksikse sayısal fark bilgilendirme amacıyla gösterilir ve CI bütçe kararına katılmaz.

| Eski kullanım | Hedef kullanım |
|---|---|
| PerfSentinel’de `CookManifest` ve `BaselineCookManifest` | Foundation hedef profilinde güncel ve önceki envanter |
| `perf_sentinel_cook.py`, `--cook-manifest`, `--baseline-cook-manifest` | Foundation’ın `EFAssetAudit` komutunda `-BuildInventory` ve `-BaselineInventory` |
| `bEnableFoundationAssetMetrics` | Foundation’da tek ölçüm ayarı. Önceki açık tercih kurulum sırasında bir kez aktarılır. |
| PerfSentinel’in paket tablosu, asset filtresi ve **Open asset** eylemi | Foundation Asset Inspector’da paket ayrıntısı ve Content Browser’a geçiş |

Geçiş sürümünde eski parametreleri kullanan otomasyonlara yeni komutu gösteren bir hata döndürülür. Kullanıcı girdileri sessizce yok sayılmaz. Son sürümde eski seçenekler, yönlendirme betiği ve gömülü kopyalar PerfSentinel dağıtımında yer almaz.

### CI örneği

Aşağıdaki komut, paketleme sonunda envanteri üretilmiş bir hedefi denetler. `-Unified`, `-Profile`, `-BuildInventory`, `-BaselineInventory` ve `-FailOnPolicy` birleşik akışta kullanılabilir. Profil biçimi ve komutlar [kullanım kılavuzunda](AssetManagement.md) yer alır.

```sh
UnrealEditor-Cmd Demo.uproject -run=EFAssetAudit -unattended -NullRHI \
  -Unified -Profile=Win64Shipping -Roots=/Game/Maps/L_Menu -Manager \
  -BuildInventory=Saved/Assets/Current.json \
  -BaselineInventory=Saved/Assets/Previous.json \
  -Report=Saved/Assets/Report.json
```

Tek profil kökleri, zorunlu ve yasak paketleri, beklenen kaynakları, tarama sınırlarını ve isteğe bağlı bayt bütçelerini tanımlar. Örneğin bir proje menü için 256 MiB erişilebilir içerik ve derleme başına 50 MiB artış sınırı seçebilir. Bunlar örnek değerlerdir. Çalışma anındaki [`FEFAssetLoadLimits`](../Source/ExtendedFoundation/Public/Assets/EFAssetLoadTypes.h) ile paket bütçeleri birbirinden bağımsızdır.

İlk kurulum yalnız rapor üretir. CI’da `-RequireComplete` istenen kapsam eksikse, `-FailOnPolicy` ise doğrulanmış bir engelleyici kural ihlalinde çıkış kodu `1` verir. Geçersiz girdi, açıkça istenen karşılaştırmanın çalıştırılamaması veya rapor yazma hatası `2` döndürür. Diğer durumlarda kod `0` olur. Temizlik adayları tek başına derlemeyi durdurmaz.

<a id="uygulama-plani"></a>

## 8. Uygulama planı

İşaretli görevler için uygulama ve eldeki doğrulama birlikte incelendi. Açık kutular gerçek Unreal editörü, proje veya paket çıktısıyla tamamlanacak kontrolleri içerir. Çevrimdışı sınamalar ve geçici C++ uyumluluk testleri motor derlemesi yerine geçmez.

| Kapsam | Doğrulama kaydı |
|---|---|
| P0–P1 | [Çağrı ve sahiplik envanteri](AssetCallers.md), [iki oturumlu örnek](../Scripts/tests/fixtures/runtime.json), [ölçüm testleri](../Source/ExtendedFoundation/Private/Assets/EFAssetMetrics.cpp) |
| P2–P3 | [Grafik ve oturum testleri](../Source/ExtendedFoundationEditor/Private/Assets/EFAssetAuditTests.cpp), [envanter, arşiv ve kural testleri](../Scripts/tests/test_ef_asset_report.py) |
| P4 | [Eski rapor örnekleri](../../Tests/PluginPlans/Fixtures/PerfSentinelV4/README.md), [bağımsız analizi engelleyen test](../../Tests/PluginPlans/test_asset_boundary.py) |
| P5 | [Yükleyici denetimi](../../Tests/PluginPlans/test_asset_callers.py), [montaj ve satranç testleri](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Tests/EGGameplayAssetTests.cpp) |
| P6 | [PlanTrial ve paket kontrolleri](../../Tests/PluginPlans/README.md#foundation-asset-geçişi), [karşılaştırma ve ölçek sınaması](../../Tests/PluginPlans/asset_acceptance.py), [CI çıktıları](../../.github/workflows/extended-assets.yml) |

Örnek derleme `Menu-42` için bağımsız betikler ve depo içindeki araçlar aynı JSON’u üretti. Altı paket toplam 24 MiB’dan 88 MiB’a çıktı. Eksik bir sıkıştırma ölçümü nedeniyle sıkıştırılmış fark bilinmiyor. Kapsam, bütçe ve hatalı girdi denemelerinde beklenen çıkış kodları alındı. Ölçek sınaması 20.000 düğüm ve 60.000 bağlantı içeriyor.

**Kalan doğrulama** · P1 ve P5 için gerçek oyun örneklerinde harita değişimi, dedicated server, yerleştirme ve tüketici testleri bekliyor. P3 için Slate ve commandlet sonuçları aynı projede karşılaştırılmalı. P4 için Blueprint derlemesi ve paketlenmiş eklenti denetlenmeli. P6 için her iki motor sürümünde bağımsız derleme, gerçek bir takılmadan geçiş ve paket kontrolleri gerekiyor.

**Sıra** · P0 kapsamı sabitler. P1 ve P2 ortak sözleşme üzerinde paralel ilerleyebilir. P3 iki akışı Inspector’da birleştirir. P4’te eşdeğerliği doğrulanan özellikler PerfSentinel’den çıkarılır. P5 tüketicileri taşır. P6 yayın öncesi son kontroldür.

### P0 · Mevcut davranışı kaydet

- [x] **P0.1** C++ ve Blueprint çağrılarını, doğrudan `RequestAsyncLoad` kullanan yerleri ve varlık ayarlarını listele. Her satıra mevcut sahibi, hedef Foundation API’sini ve korunacak davranışı yaz. Bölüm 4’teki ortak veri sözleşmesinde şema sürümünü ve hedef profilini belirle. Derleme, koşu, oturum, süreç ve istek kimliklerini tanımla.
- [x] **P0.2** Test verisi olarak iki PIE oturumu, ortak paket kullanan iki harita, iki uyumlu derleme, eksik DLC ve kesilmiş iz hazırla. Beklenen paket sayılarını, süre birimlerini ve boyut farklarını kaydet.
- [x] **P0.3** PerfSentinel’in geçiş öncesi raporunu, eski ayar dosyasını, komut satırını ve `AssetPath` kullanan bir Blueprint örneğini test girdisi olarak sakla.

### P1 · Foundation yükleme ve ölçüm katmanını birleştir

- [x] **P1.1** [Takipli yükleyicide](../Source/ExtendedFoundation/Private/Assets/EFAssetLoadSubsystem.cpp) istek, kuyruk, zaman aşımı, sonuç ve lease ölçümlerinin tek üreticisini tanımla. Süreç kapsamındaki `Preload` ile senkron geri dönüşleri ayrı tut.
- [x] **P1.2** `PerfSentinelAssetMetrics::Measure` içindeki sayaç, süre ve anlık değer hesaplarını Foundation’a taşı. Tek ayarla etkinleştir. Ölçüme asset yolu, grup etiketi veya sahip adı ekleme.
- [ ] **P1.3** [İstek testlerinde](../Source/ExtendedFoundation/Private/Tests/EFAssetRequestTests.cpp) boş grup, hazır nesne, yinelenen yol, zorunlu hata, iptal, geç yanıt, iki bağımsız lease ve harita geçişini doğrula.
- [x] **P1.4** Aynı istek numarasını kullanan iki PIE oturumunu ayır. Kuyruğa girmeyen istekte bekleme süresinin boş kaldığını ve her olayın bir kez sayıldığını doğrula.

### P2 · Foundation paket grafiğini ve envanterini oluştur

- [x] **P2.1** [Tarayıcıya](../Source/ExtendedFoundationEditor/Private/Assets/EFAssetAuditGraph.cpp) kaynak köklerini, tür bilgili tüm kenarları ve ters bağlantı dizinini ekle. Eski rapordaki en kısa açıklama zincirini koru.
- [x] **P2.2** Dinamik sağlayıcıların beklenen ve gerçekleşen kapsamını kaydet. Aday filtresi, okunamayan katalog ve derinlik, paket veya bağlantı sınırı nedeniyle eksilen verileri raporla.
- [x] **P2.3** Cook kayıtlarını, Pak ve IoStore envanterini aynı derleme kimliğiyle içe al. Kaynak paketi, cook kaydını ve dağıtımda doğrulanan paketi ayrı durumlarda sakla.
- [x] **P2.4** `compare_cook_manifests` işlevini ve `test_perf_sentinel_cook.py` senaryolarını Foundation’ın `Scripts/` dizinine taşı. V1 okuma, bağlam doğrulama, boyut farkı ve chunk hesabını tek uygulamada tut.
- [x] **P2.5** [Grafik testlerine](../Source/ExtendedFoundationEditor/Private/Assets/EFAssetAuditTests.cpp) döngü, elmas grafik, iki kökten erişim, yalnız SQL üzerinden erişim ve eksik sağlayıcı örneklerini ekle. Örnekteki artışın toplamda 64 MiB olduğunu ve eksik sıkıştırılmış boyutun bilinmiyor kaldığını doğrula.

### P3 · Tek Inspector ve tek raporu devreye al

- [x] **P3.1** Bölüm 4’teki ortak kayıtları ve `Extended.AssetReport.1` okuyucu ve yazıcısını hazırla. Eski izleri ve bağımlılık raporlarını kapsam bilgisiyle içe al. Bozuk veya yarım dosyayı reddet.
- [x] **P3.2** Paket listesi, bağımlılıklar, canlı kullanım, karşılaştırma ve bulguları aynı seçime bağla. Referans kaldırma önizlemesinde gerçek içerik değiştirilmeden ortak kalan paketleri göster.
- [x] **P3.3** Foundation editör modülünde `TraceServices` ile `.utrace` dosyasını doğrudan oku. `load_requests`, `package_loads` ve `export_loads` ilişkilerini çöz. `asset_loading` kuralını bu kayıtlara uygula. Aynı isteğe ait tüm satırları kullan. Kısmi, çakışan ve eşleşmeyen kayıtları ayrı göster.
- [ ] **P3.4** Bölüm 6’daki kuralları ve hedef profilini ortak analiz işlevine bağla. Inspector ile `EFAssetAudit` için aynı girdinin aynı bulgu kodlarını, sayıları ve kapsamı ürettiğini karşılaştır.
- [ ] **P3.5** Foundation editör modülünde koşu ve zaman aralığıyla Inspector açma arayüzünü yayımla. Eşleşmeyen oturumda önceki seçimin temizlendiğini test et. PerfSentinel kapalıyken tüm inceleme akışını tamamla.

<a id="perfsentinel-temizligi"></a>

### P4 · PerfSentinel’in bağımsız asset incelemesini kaldır

Her yeteneği önce Foundation’da P0 örnekleriyle doğrula. Sonra aynı değişiklikte ilgili çağrıları yeni merkeze geçir ve eski uygulamayı sil. İki sistemi birlikte çalıştırarak üretimde çift kayıt oluşturma.

- [x] **P4.1 · Çalışma zamanı.** `PerfSentinelAssetMetrics.h/.cpp`, `PerfSentinelAssetMetrics::Start()` ve `PerfSentinelAssetMetrics::Stop()` çağrıları, doğrudan `EFAssets::OnAssetEvent` aboneliği ve `bEnableFoundationAssetMetrics` seçeneğini kaldır. Eski tercihi aktardıktan sonra ayarı yalnız Foundation’dan yönet.
- [x] **P4.2 · Yapılandırma ve komutlar.** `PerfSentinelSettings.h`, `PerfSentinelTypes.h` ve `PerfSentinelPythonRunner.cpp` içinden güncel ve önceki manifest alanlarını ve argüman üretimini kaldır. CI çağrılarını Bölüm 7’deki Foundation komutuna geçir.
- [ ] **P4.3 · Betikler ve dağıtım.** `perf_sentinel_cook.py` dosyasını, eski test kopyasını, analiz betiğindeki içe aktarmayı ve `UnrealExtendedPerfSentinelEditor.Build.cs` içindeki `cook` dağıtım kaydını kaldır. Eklentinin paketlenmiş çıktısında betik veya yönlendirici kalmadığını doğrula.
- [x] **P4.4 · Analiz.** `PerfSentinelAnalyzeCommandlet.cpp` ve `perf_sentinel_analyze.py` içinden paket ayrıntısı üretimini, paket sıralamasını ve `asset_loading` kuralını çıkar. `perf_sentinel_studies.py` içindeki istekten pakete geçişi ve cook özetlerini kaldır. Genel yükleme gecikmesi, iş parçacığı süreleri ve I/O ölçümlerini paket ayrıntısı saklamadan koru.
- [x] **P4.5 · Rapor ve sorgular.** `perf_sentinel_contract.py` ve `perf_sentinel_query.py` içindeki `cook_packages`, `cook_chunks`, paket bazlı tablolar, asset dizinleri ve filtreleri temizle. Yeni kanıt satırlarına yalnız performans için gereken alanları yaz. Ham JSON üzerinden ikinci bir paket sorgusu açılamadığını test et.
- [x] **P4.6 · Editör.** `PerfSentinelReportView.h/.cpp` içindeki cook özeti, paket sayfaları, **Packages for this request**, `OpenAsset` ve `TryLoad` yolunu kaldır. Performans kaydında tek bir **Foundation Asset Inspector’da incele** eylemi bırak.
- [ ] **P4.7 · Ajan ve Blueprint.** `PerfSentinelAgentTypes.h` ve `PerfSentinelAgentToolset.cpp` içindeki `AssetPath` sorgusunu emekliye ayır. Mevcut Blueprint bağlantılarını yeni açma arayüzüne taşı. Eski pinleri kaldırmadan önce örnek projeyi derle ve geçiş yönergesini yayımla.
- [x] **P4.8 · Eski kayıtlar.** PerfSentinel’in `4.0.0` rapor sözleşmesindeki kırıcı değişikliği yeni ana sürümle yayımla. Arşivleri değiştirmeden performans alanlarını aç. Eski paket satırlarını içe aktarmak için Foundation okuyucusunu kullan. Genel `GetEvidence` sorgusunun bu ayrıntıları geri getirmediğini kontrol et.
- [x] **P4.9 · Test ve belgeler.** [PluginPlans](../../Tests/PluginPlans/validate.py) içindeki `PerfSentinel.Telemetry.FoundationAssets` zorunluluğunu yeni Foundation testiyle değiştir. `Analysis.StudyInputs`, `Analysis.DashboardNavigation` ve Python çalışmalarını güncelle. Eski ayar ve komut örneklerini iki eklentinin belgelerinden çıkar.

**P4 çıkış koşulu** · PerfSentinel yalnızca performans kaydını üretir ve ilgili zaman aralığını Foundation’a iletir. Asset sonuçları üretmek, aramak veya açmak için PerfSentinel’de çalışan bağımsız bir yol kalmaz.

### P5 · Oyun sistemlerini ortak yükleyiciye geçir

- [ ] **P5.1** Loading’de zorunlu içerikle görselleri ayrı gruplarda tut. Placement’ta hızlı A → B seçimi ve dünya kapanışını dene. Dedicated server’da görsel yükleme başlamadığını doğrula.
- [x] **P5.2** Montajın ve satranç masasının doğrudan motor yüklemelerini Foundation’a taşı. İptalden sonra animasyon başlamasın. Satranç görselleri ve etkileşim içeriği bağımsız iptal edilebilsin.
- [ ] **P5.3** SQL’de yalnız önbellek dışındaki yolları takipli yükleyiciye ver. Kısmi başarı, satır sırası, hazır sonuçta `Ticket=0`, pin ve LRU davranışını koru. Animation sayfa yenilemesini ve Meta katalog çözümlemesini sınamaya ekle.
- [x] **P5.4** Kalan doğrudan yükleme çağrılarını yeniden tara. Oyun örneği gerektirmeyen uyumluluk çağrılarını gerekçeleriyle kaydet. Yeni sahipli işlerin ikinci bir kuyruk veya yönetici oluşturmasını engelle.

<a id="yayin-kosullari"></a>

### P6 · Yayın koşulları

- [ ] **P6.1 · Bağımsızlık.** Foundation’ı tek başına derle. Önce tek başına, sonra PerfSentinel, Debug ve dinamik sağlayıcılarla aynı veri üzerinde çalıştır. Aynı girdiler için analiz sonuçları değişmemeli.
- [x] **P6.2 · Tek merkez.** CI’da PerfSentinel’in kaynaklarını ve dağıtım dosyalarını denetle. Kaldırılan analiz betiği, doğrudan asset aboneliği, manifest seçenekleri veya asset sayfaları yeniden eklenirse denetim başarısız olmalı.
- [ ] **P6.3 · Uçtan uca geçiş.** Bir takılmadan Inspector’a git. Doğru koşuyu ve paketi doğrula. Eksik kayıtla tekrarla. Eski seçim, yerel tarama veya ikinci rapor oluşmamalı. Kare, CPU, GPU, bellek ve I/O raporlarını P0 ile karşılaştır.
- [ ] **P6.4 · Paketleme.** UE 5.6 ve 5.8 için [PlanTrial](../../Tests/PluginPlans/README.md) üzerinden Development ve Shipping çıktıları al. Desteklenen Pak ve IoStore hedeflerinde bilinen paketi, bilerek eksiltilmiş zorunlu paketi ve okunamayan envanteri ayrı ayrı dene. Shipping’de geliştirme haritaları, editör modülleri ve ayrıntılı izleyici bulunmamalı.
- [x] **P6.5 · Ölçek ve iptal.** Büyük grafikte süre, bellek, düğüm ve bağlantı sayılarını ölç. UObject erişimini oyun iş parçacığında, kopyalanmış kayıtların hesaplarını arka planda tut. İptal edilen tarama yeni raporun üzerine yazmamalı.
- [x] **P6.6 · Otomasyon.** Raporlama, eksik kapsam, bütçe ihlali ve geçersiz girdi için beklenen `0/1/2` çıkışlarını doğrula. Derleme kimliğini, test çıktısını ve örnek birleşik raporu yayın kaydına ekle.

### Geçiş sırasında sorun çıkarsa

Açık yükleme işleri başlatıldıkları yolda tamamlanır veya iptal edilir. Bir oyun tüketicisi başarısız olursa yalnız o tüketicinin geçişi bekletilir. PerfSentinel bağlantısı başarısız olursa geçiş eylemi devre dışı bırakılır ve mevcut performans işlevleri çalışmaya devam eder. Eski asset analiz kodu yedek olarak etkinleştirilmez. Sürüm geri alınacaksa birbiriyle uyumlu Foundation ve PerfSentinel sürümleri birlikte geri alınır.
