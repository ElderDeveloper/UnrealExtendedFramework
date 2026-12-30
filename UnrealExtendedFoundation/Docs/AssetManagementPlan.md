# Unreal Extended Foundation · Asset yönetimi geliştirme planı

**Durum** Foundation 1.9 için tasarım geçmişi · **İncelenen sürüm** [main / 6e1f620][base] · **Hedef** UE 5.6 ve 5.8

> **Öneri** Mevcut `EFAssets` yardımcılarını koruyalım. Yükleme sonucunu, iptali ve kullanım süresini takip etmesi gereken sistemlere Foundation içinde isteğe bağlı bir API ekleyelim. İlk kullanım alanı Gameplay Placement olsun. SQL kendi veri ve önbellek kurallarını yönetmeye devam etsin.

**Güncel uygulama** P0–P4 kodu, bağımsız pilot ayarları ve isteğe bağlı sınırlar için [Foundation 1.9 kullanım kılavuzuna](AssetManagement.md) bak. Aşağıdaki “bugün” ifadeleri ve kaynak bağlantıları tasarımın hazırlandığı 6e1f620 sürümüne aittir. Kodun eklenmesi motor, paketleme ve performans kabulü anlamına gelmez. Gerçek koşuların ölçüm ve kabul ölçütleri 8. bölümdedir.

## 1. Hangi sorunu çözüyoruz?

Yerleştirme ekranında A parçasından hemen B’ye geçen bir tasarımcı şu üç soruyu yanıtlayabilmeli.

1. B’nin mesh’i hazır mı, yoksa sadece yükleme çağrısı mı tamamlandı?
2. A’nın geciken yanıtı B’nin önizlemesini değiştirebilir mi?
3. Önizleme kapandığında ortak materyali tutan başka bir istek kaldı mı?

Bugün farklı sistemler bu soruların bir bölümünü kendi kodlarında yanıtlıyor. Foundation, **hangi kaynağın hangi istek için yüklendiğini, ne kadar beklendiğini ve ne zaman serbest bırakıldığını** ortak biçimde ifade edebilir. Hangi mesh’in zorunlu olduğu, eksik görselde ne gösterileceği, hangi SQL satırının geçerli sayıldığı ilgili tüketicide kalır.

| Karar | İlk sürüm |
|---|---|
| Paketleme | Mevcut `ExtendedFoundation` ve `ExtendedFoundationEditor` modülleri. Yeni plugin veya modül yok. |
| Yükleyici | Mevcut `FStreamableManager` ve `EFAssets::Preload` korunur. Projenin `UAssetManager` sınıfına veya cook ayarlarına müdahale edilmez. |
| Sahiplik | Her takipli istek ayrı kimlik alır. Başarıyla edinilen nesneleri **lease** adı verilen bir kullanım hakkı korur. Tüketici işi bitince bu hakkı bırakır. |
| Bellek | İlk sürüm yalnızca kendi tuttuğu referansları sayar. İkinci bir kalıcı önbellek kurulmaz. |
| Öncelik | Mevcut motor önceliği kullanılır. Ek kuyruk ve bütçe algoritmaları ölçüm sonucuna bağlanır. |
| Uyumluluk | Eski çağrılar aynı imzalarla ve aynı zamanlamayla çalışır. Yeni özellikleri kullanan modüller kademeli geçer. |

**İlk pilotun başarı ölçütü** A → B → kapat senaryosunda yalnız B görüntülenir. A’nın geciken sonucu tüketiciye uygulanmaz. Seçilen önizleme yolunda senkron yükleme girişimi ve kapanıştan sonra açık kalan Foundation lease sayısı sıfırdır. Bunlar henüz ölçülmemiş kabul hedefleridir.

## 2. Bugün hangi parçalar var?

[EFAssetLoading.h][api] iki `Preload` imzası, nesne için `TryResolve`, nesne ve sınıf için `Resolve` sağlıyor. [Uygulama][impl] eklentilerin paylaştığı tek statik `FStreamableManager` kullanıyor.

| Bugünkü davranış | Tasarıma etkisi |
|---|---|
| `Preload` yalnız `IsNull()` olan yolları çıkarır. Kalan liste boşsa geri çağrı dönüşten önce çalışır ve handle boş döner. | Eski kodun zamanlaması sabitlenmeli. Başlık açıklamasındaki “invalid paths” ifadesi uygulamanın yaptığı filtreyle eşleştirilmeli. |
| Dolu listede motorun yükleme temsilcisi tetiklenir. Geri çağrı veri taşımaz. | Her yolun başarıyla çözüldüğünü ve beklenen türü ayrıca sınamak gerekir. |
| Çağıran `TSharedPtr<FStreamableHandle>` saklar. İkinci imza `TAsyncLoadPriority` kabul eder. | Ham handle’ın iptal temsilcisi ve ömrü tüketicinin kontrolünde kalır. |
| `TryResolve` diske gitmez. `Resolve` gerekirse `LoadSynchronous` çağırır. | Bekleyebilen kodda sınıflar için de `TryResolve` gerekli. Mevcut bloklayan çağrıların işlevi topluca değiştirilmemeli. |
| `ReportSynchronousLoad` geliştirme derlemesinde yol başına ilk girişimi, yüklemeden önce kaydeder. | Tek günlük satırından işlem sayısı, başarı veya takılma süresi hesaplanamaz. |

### Kullanım envanteri

| Eklenti | Kaynak dosyası | `Preload` | `Resolve` | `TryResolve` |
|---|---:|---:|---:|---:|
| Framework | 10 | 11 | 10 | 3 |
| Gameplay | 9 | 4 | 12 | 0 |
| Animation | 3 | 3 | 4 | 3 |
| Foundation | 1 | 1 | 1 | 0 |
| GAS | 1 | 1 | 1 | 0 |
| Save | 1 | 1 | 1 | 0 |
| SQL | 1 | 1 | 0 | 0 |
| **Toplam** | **26** | **22** | **29** | **6** |

Sayım, incelenen commit’te eklenti köklerindeki `Source/` altında 2.704 izlenen `.cpp` ve `.h` dosyasını kapsar. Editör kodu dahil. `Tests/`, `ThirdParty/`, `EFAssetLoading.h/.cpp`, açıklamalar ve metin sabitleri hariç. Sütunlar doğrudan `EFAssets::` çağrı noktalarını sayar. **29, senkron yüklemeye düşebilen kod noktası sayısıdır.** Oyun sırasında bunların kaçının diske gittiği ölçülmelidir.

## 3. Sorumluluklar nerede kalmalı?

| Sahip | Mevcut dayanak | Sınır |
|---|---|---|
| **Foundation** | [Hafif modül bağımlılıkları][build], [sonuç tipi][result], [asenkron taban][async] | Soft path, beklenen tür, yükleme mekanizması, takipli istek, kullanım süresi ve ölçüm. |
| **Framework** | [Geçiş hazırlığı][travel], [nesne havuzu][pool] | Harita geçişini başlatmak, dünyayı hazır saymak, görsel seçmek ve aktör üretmek. |
| **Gameplay ve GAS** | [Placement oturumu][placement], [yetenek girdisi][gas] | Seçimin hâlâ geçerli oluşu, önizleme politikası, girdi bağlama ve oyun kuralları. |
| **SQL** | [Varlık çözümleyici][sqlcode], [SQL asset sözleşmesi][sqlcontract] | Kolon okuma, SQL NULL, sonuç sırası, satır hataları, pin, kapsam, kapasite ve LRU. |
| **SQL Gameplay** | [Katalog editörü][sqleditor] | İçeriğin anlamı ve hangi satırların ne zaman isteneceği. Foundation tablo adı, öğe veya görev tipi bilmez. |
| **Animation** | [Motion page yaşam döngüsü][animation] | Sayfa okuyucuları, nesil doğrulaması, GPU aktarımı ve CPU/GPU bütçeleri. Bir `UObject` örneğinin yüklenmesi çizime hazır olduğu anlamına gelmez. |
| **Debug ve PerfSentinel** | [Playtest kaydı][debug], [metrik API’si][perf] | Koşu kimliği, kayıt, karşılaştırma ve raporlama. Bağlantı gözlemci modülünden Foundation’a kurulur. |

### SQL ile aynı kaynağı kullanan iki sistem

Bir mağaza listesi SQL üzerinden `T_Crate` ikonunu tutuyor. Yerleştirme paneli aynı ikonu bağımsız bir grup içinde istiyor. Panel kapanınca Foundation kendi referansını bırakır. SQL kapsamındaki pin, erişim sırası ve sayaçlar korunur. SQL kapsamı önce kapatılırsa panelin lease’i ikonu korumaya devam eder.

[SQL çözümleyicisi][sqlcode] bugün her çağrıya ayrı ticket ve handle verir. Önbellekten veya boş girdiden dönerken geri çağrı aynı çağrı içinde çalışabilir ve ticket `0` olabilir. Adlandırılmış kapsam veritabanı kapandığında ve harita geçişinde yaşayabilir. Bunlar uyumluluk testlerine yazılmalı. İlk sürümde SQL mevcut `EFAssets::Preload` yolunda kalır.

**Önemli ayrım** Tek bir Foundation sayacı Unreal’daki tüm güçlü referansları bilemez. Araç “Foundation’da 0 aktif lease” diyebilir. Nesnenin bellekten çıktığını ancak ayrı bir ölçüm doğrulayabilir.

## 4. Önerilen çalışma modeli

```text
Basit çağrı veya editör aracı ─────────────────────┐
                                                   ▼
Oyun sistemi ──► UEFAssetLoadSubsystem ──► EFAssets::Preload
                 │ Oyun örneğine özel              │
                 ├─ Bekleyen istekler              ▼
                 └─ Aktif lease’ler        FStreamableManager
                                           Süreçte ortak
```

Tüm yönetim işlemleri oyun iş parçacığında yürür. `UEFAssetLoadSubsystem` yalnız takipli akışın durumunu tutar. Oyun örneği olmayan [Localization Workbench önizlemesi][loc] gibi editör çağrıları mevcut yardımcıları kullanmayı sürdürür.

### Önerilen C++ ve Blueprint yüzeyi

Aşağıdaki adlar API taslağıdır. Bu sürümde başlık dosyalarında bulunmazlar.

| İşlem veya tip | Sözleşme |
|---|---|
| `EFAssets::TryResolve(TSoftClassPtr<T>)` | Yüklüyse geçerli `UClass*`, aksi halde `nullptr`. Diske erişmez. |
| `FEFAssetItem` | Soft path, nesne veya sınıf türü, beklenen temel sınıf ve zorunluluk. |
| `FEFAssetRequestOptions` | İstek etiketi, öncelik, süre sınırı ve ömür kapsamı. Etiket yalnız tanı içindir. |
| `RequestAssets(Owner, Items, Options, OnComplete)` | Hemen opak bir `FEFAssetRequestId` döndürür. Geçerli bir oyun örneğinde sonuç en erken sonraki oyun iş parçacığı turunda gelir. |
| `FEFAssetBatchResult` | `FEFResult`, giriş sırasıyla öğe sonuçları, isteğe bağlı hata sayısı ve varsa `FEFAssetLease`. Her öğede yol, durum ve çözülen nesneye zayıf erişim bulunur. |
| `CancelRequest(Id)` | Sonuçlanmamış isteği iptal eder. İkinci çağrı etkisizdir. İstek tamamlanmışsa açık lease’e dokunmaz. |
| `ReleaseLease(Lease)` | İlgili kullanım hakkını bir kez bırakır. Kopyalanan kimlik yeni bir kullanım hakkı üretmez. |
| `GetAssetSnapshot()` | Bekleyenler, sahipler, süreler ve tutulan yolların salt okunur özetini verir. İnceleme yeni yükleme başlatmaz. |

Kimlikler oyun örneği oturumunu ve artan bir yerel sayacı birlikte taşır. Başka PIE örneğinden gelen, süresi geçmiş veya varsayılan kimlikle iptal ve bırakma reddedilir. Kimlikler kayda ve ağa yazılmaz. Aynı etiketi kullanan iki widget birbirini iptal edemez.

**Blueprint akışı** Önerilen **Load Asset Group** düğümü [UEFAsyncActionBase][async] üzerine kurulur. `OnSuccess` sıralı sonuçları ve lease’i verir. `OnFailure` hata kodu ile öğe tanılarını verir. **Async Task → Cancel** bekleyen işi sonlandırır. Panel kapanırken **Release Asset Lease** çağrılır. Ham `FStreamableHandle` Blueprint’e açılmaz. Düğümün kendi süre sayacıyla alt sistem sayacı aynı anda kurulmaz.

### Bir isteğin işlenmesi

1. **Kaydet.** Kimliği ve zayıf sahibi, motor çağrısından önce kaydet. Standart kapsam mevcut dünya olsun. Harita geçişi boyunca yaşaması gereken tüketici açıkça `GameInstance` kapsamı seçsin. Kapsam, yok edilmiş sahibin ömrünü uzatmasın.
2. **Doğrula.** İlk sürümde üst düzey nesne ve sınıf yollarını kabul et. Boş istek listesi başarılı bir boş sonuçtur. Boş zorunlu girdi `InvalidArgument`, boş isteğe bağlı girdi `Unset` üretir. Boş olmayan hatalı yollar `InvalidArgument` üretir. Söz dizimi doğru bir yolun pakette bulunması ayrıca sınanır.
3. **Tekilleştir.** Yüklemeye giden yolları tekilleştir, özgün satır sırasını ve her satırın indeksini koru. Aynı yol için iki ayrı tür beklentisini bağımsız değerlendir. İstekler arasında paylaşılan, dışarıdan iptal edilebilir tek bir handle oluşturma.
4. **Yükle.** Yükleme gerekiyorsa mevcut öncelikli `Preload` çağrısını kullan. Yükleme beklenirken handle oluşmazsa durumu hemen yeniden doğrula. Çözülemeyen girdileri `NotAvailable` ile kapat. Motorun iptal bildirimini `Cancelled` olarak işle. Önceden çözülmüş nesneleri de sonuç teslimine kadar güçlü referansla koru.
5. **Sonucu doğrula.** Oyun iş parçacığında önce kimliği, sahibini ve kapsamı sınayıp her yolu yeniden çöz. Nesne için `IsA`, sınıf için `UClass` ve `IsChildOf` kontrolü yap. Yükleme sonunda çözülemeyen yol `NotFound`, yanlış tür `TypeMismatch` üretir. Burada senkron yeniden deneme yapılmaz.
6. **Teslim et.** Başarıda her benzersiz geçerli nesneyi lease kaydına geçir. Güçlü referansları GC’nin görebildiği bir alanda veya `TStrongObjectPtr` ile sakla. Tanı geçmişi bu nesnelere referans tutmasın. Geçici handle’ı ancak bundan sonra bırak. Bekleyen kaydı kullanıcı kodundan önce çıkar. [TEFPendingCalls][pending] bu sıraya örnektir. Boş callback de kimlik alabildiği için işlem durumunu yalnız callback tablosundan türetme.
7. **Temizle.** `ReleaseLease`, ilgili dünya kapanışı, sahibin kaybı veya alt sistemin kapanışı Foundation referanslarını bırakır. Zayıf sahipleri yalnız aktif kayıt varken denetle. Son lease bırakıldığında zorunlu GC veya süreç genelinde boşaltma işlemi başlatılmaz.

### Hata, iptal ve geç teslim kuralları

| Durum | Tüketicinin göreceği sonuç | Kaynak ömrü |
|---|---|---|
| Tüm zorunlu girdiler hazır | Başarı. Eksik isteğe bağlı satırlar kendi hatalarını taşır. | Başarılı benzersiz nesneler için bir grup lease’i. Boş sonuçta lease yok. |
| Zorunlu girdi başarısız | Giriş sırasındaki ilk zorunlu hata grubun kodu olur. Öğe sonuçları tanı için korunur. | Kısmi gruba kullanım hakkı verilmez. Geçici tutuşlar bırakılır. |
| Geçerli sahip isteği iptal eder | Bir kez `Cancelled`. Aynı yolu bekleyen diğer isteğin sonucu değişmez. | Yalnız o isteğin handle’ı kapatılır. |
| Süre sınırı aşılır | Bir kez `TimedOut`. Sonraki motor yanıtı yok sayılır. | Süre, istek kabulünden başlar. `0` sınırı kapatır. |
| Sahip yok edilir, dünya kapsamı kapanır veya PIE biter | İç kayıt kapanır. Geçersiz nesneye veya kapanan dünyaya kullanıcı çağrısı yapılmaz. | Bekleyen istekler ve ilgili lease’ler temizlenir. |
| Bitmiş isteğin geç bildirimi gelir | Kimlik artık bekleyenler tablosunda bulunmaz. İkinci teslim yoktur. | Yeni bir lease oluşturulmaz. |

İptal, zaman aşımı ve tamamlanma aynı oyun iş parçacığında tek bir sonlandırma işlevinden geçer. Teslim kuyruğuna girmiş ancak henüz bitmemiş iş iptal edilebilir. Son tarih dolmuşsa geç gelen başarı zaman aşımını geçersiz kılamaz. Mantıksal iptal, motorun o paket için tüm disk işini durdurduğu anlamına gelmez.

**Örnek sonuç** Aynı ikon ilk iki satırda farklı türlerle istenmiş, son satırın yolu boş bırakılmış olsun.

| Girdi | Beklenti | Sonuç |
|---|---|---|
| 0 · `/Game/UI/T_Crate.T_Crate` | Zorunlu `UTexture2D` | `Ready` |
| 1 · aynı yol | İsteğe bağlı `USoundBase` | `TypeMismatch` |
| 2 · boş | İsteğe bağlı ikon | `Unset` |

Yükleme gerekiyorsa yükleyiciye bir benzersiz yol gider. Tüketici üç satır, başarılı bir grup sonucu ve bir nesneyi koruyan tek lease alır. İkinci satır zorunlu seçilirse grup `TypeMismatch` ile biter ve lease verilmez.

## 5. İlk iki uygulama

### A. Gameplay Placement · hızlı seçim değiştirme

[Oturum][placement] yükleme tamamlandığında `Generation` ve `Preparing` kontrolü yapıyor. [Önizleme][preview] materyal, mesh ve aktör sınıfını gerektiğinde senkron çözebiliyor. Pilot, mevcut nesil kontrolünü koruyarak yeni tip ve başarı kontrollerini önizlemenin başına taşır.

| An | İşlem | Beklenen gözlem |
|---|---|---|
| 0 | A seçilir. Mesh henüz yüklü değildir. | `Placement.Preview` isteği 41 açılır. |
| 1 | A bitmeden B seçilir. | Nesil artırılır, 41 iptal edilir, B için 42 açılır. |
| 2 | İki parça aynı ghost materyalini kullanır. | A’nın iptali B’nin handle’ını etkilemez. |
| 3 | B tamamlanır. A’nın eski motor bildirimi sonradan gelir. | Yalnız 42 önizlemeyi başlatır. 41 tekrar açılamaz. |
| 4 | Panel kapatılır. | Önizleme bileşenleri temizlenir, B’nin lease’i bırakılır. SQL veya başka bir oyuncunun referansları değişmez. |

**Uygulama ayrıntısı** Hangi mesh veya sınıfın yeterli olduğunu renderer belirler. Statik ve iskeletli mesh birbirine alternatifse ikisini birden zorunlu işaretleme. Geçerli geometrisi olmayan seçim için Gameplay açık bir hata döndürsün. Eksik isteğe bağlı ghost materyalinde hazır bir varsayılan kullanılabilir. Paketli denemede [varsayılan ghost materyalinin cook kuralını][ghost] ayrıca doğrula. Bu kararlar Gameplay’de kalır.

Aşağıdaki akış yalancı koddur. İstek tamamlanmış ama seçim değişmişse başarılı sonuçla gelen lease de bırakılır.

```text
Seçim değiştiğinde
    Generation değerini artır
    Önceki bekleyen isteği iptal et
    Eski önizlemeyi kapat ve kullanım hakkını bırak
    Yeni seçim için beklenen nesli ve istek kimliğini sakla

Sonuç geldiğinde
    Sahip, nesil, istek kimliği veya Preparing durumu artık uyuşmuyorsa
        Varsa gelen lease’i bırak ve dön
    Bekleyen kimliği temizle
    Grup başarısızsa veya uygun geometri bulunamazsa
        Varsa gelen lease’i bırak, hatayı bildir ve dön
    Lease’i oturuma aktar
    Yalnızca hazır nesnelerle önizlemeyi başlat
```

### B. Framework Loading · zorunlu ve isteğe bağlı kaynaklar

[Geçişler][travel] zorunlu yolları ve görselleri bugün ayrı yükler. Aynı ayrım sürmeli. İsteğe bağlı bir satırın hatası grubu başarısız kılmaz. Yine de yavaş bir satır tüm grubun sonucunu geciktirebilir. Bu nedenle **hazır olma anları farklı olan işler ayrı istekler** olmalı.

- **RequiredAssets** geçişi durdurabilir. Hazırlık işlevi mevcut `InvalidArgument` ve `MissingRequiredAsset` sonuçlarını, engel yolunu ve `TransitionId` denetimini korur.
- **OptionalVisuals** arka planda ilerler. Hızlı sunum hazır olmayan kaynağı beklemez. Görselsiz sunucu yoluna görsel yükü eklenmez.
- **Boş grup** eski geçiş akışında aynı çağrı içinde tamamlanabilir. Yeni API ertelenmiş olduğundan bu kısa yol Framework’te korunur ve ayrıca test edilir.
- **Kapanış** [mevcut handle temizliği][release] ile aynı sahiplik sınırını izler. Harita değişiminde yaşaması gereken istekler oyun örneği kapsamına alınır. Slate ve MoviePlayer’ın kendi referansları ayrıca korunur.

### Sonraki tüketiciler

- [Object Pool][pool] sınıfı hazırlayabilir. Aktör sayısı, oluşturma maliyeti ve dünya kapanışı havuzda kalır.
- [GAS girişleri][gas] için ilk karede verilen yeteneklerle sonradan eklenen yeteneklerin senkron erişimlerini ayrı ölç. Girdi bağlanmadan geçen bir kareyi performans kazanımı olarak kabul etme.
- [Platform kataloğu][platform] ilk çözüm sonucunu saklar. Hazırlık sürerken alınan boş sonucu kalıcı “katalog yok” durumuna dönüştürmeden geçiş yap.
- [Save migration][save] için yüklenemeyen sınıfın kayıt uyumluluğuna etkisini test et. Geçiş tamamlanana kadar mevcut senkron geri dönüşü koru.

## 6. Araçlar ve ölçüm

### İlk adım · tanı

[Extended.Status][status] üzerinden oyun örneği başına bekleyen istek, aktif lease, benzersiz tutulan yol, en eski bekleyiş ve zaman aşımı sayısı verilsin. Servis kapanışında kayıt silinsin. Ayrıntılı izleme geliştirme derlemesinde kullanıcı açtığında çalışsın. Eski `Resolve` çağrıları oyun örneği taşımadığından ilişkilendirilemeyen ölçümler süreç düzeyinde gösterilsin.

| Ölçüm | Nasıl okunur? |
|---|---|
| `SyncFallbackCount` | Gerçek `LoadSynchronous` girişimlerinin tamamı. Aynı yolun tekrarı da sayılır. Bir defalık günlük filtresinden bağımsızdır. |
| `SyncFallbackMs` | Senkron çağrıdan hemen önce ve sonra ölçülen süre. Başarı ve başarısızlık ayrı kaydedilir. |
| `QueueMs` ve `RequestMs` | Kuyruk beklemesi ve kabulden sonuca kadar geçen süre. Henüz kuyruk uygulanmadıysa kuyruk ölçümü gösterilmez. |
| `ActiveLeases`, `HeldPaths` | Foundation’ın aktif kullanım hakları ve benzersiz yolları. Aynı yolu tutan iki lease, bir yol olarak sayılır. |
| `DroppedEvents` | Sınırlı geçmişten çıkarılan kayıtlar. Eksik kayıtta yokluk kanıtı üretilmez. |

### Slate · Asset Inspector

Önerilen konum **Extended Framework → Foundation → Asset Inspector**. [Gameplay Event Inspector][inspector] ile aynı menü ve yerel dosya yaklaşımı kullanılabilir. Asset kayıtlarının kendine ait sınırlı bir tamponu olsun. Yoğun yüklemeler görev geçmişini tüketmesin.

```text
ASSET INSPECTOR                    PIE 1 · Client        Pause    Export
Requests   Live leases   Sync loads   Dependencies       Search [Crate]

ID    Owner            Group                 State       Paths    Time
42    Placement_0      Placement.Preview     Ready          2/2   18 ms
41    Placement_0      Placement.Preview     Cancelled      0/2    6 ms

42    T_Crate  ·  UTexture2D                  Open asset   References
      Lease 17     Owner Placement_0          World L_Harbor
      Linked run   PlacementSwap_01           Step 2
```

Yukarıdaki değerler ekran örneğidir. Seçili kayıtta istenen ve gerçekleşen tür, kaynak yol, öncelik, sahip, dünya, süreler ve sonlandırma nedeni yer alır. Geçmiş kaydı yalnız değer kopyaları tutar. Sekmenin açık kalması bir varlığın ömrünü uzatmamalı. Klasik `Preload` handle’ları için sahibi bilinmiyorsa **bilinmiyor** yazılmalı.

**Debug ve PerfSentinel** Tüketici varsa `RunId`, adım ve `TransitionId` alanlarını geçer. [PlanTrial][trial] mevcut kayıt ve işaretleme örneğidir. PerfSentinel adaptörü süre ve sayaçları [ReportMetric][perf] ile aktarabilir. Metrik adları sabit kalır. Dosya yolu, kullanıcı adı veya her istek için farklı kimlik metrik adına eklenmez. Ayrıntılı kayıt yerel ve isteğe bağlıdır. Shipping’de tanı kayıtları ve dışa aktarma kapalı kalır.

### Bağımlılık ve kullanılmayan içerik analizi

Editör, Asset Registry üzerinden hard, soft ve management ilişkilerini sınırlı derinlikte, döngüleri ve ziyaret edilen paketleri izleyerek tarar. Sonuçta ilişki türü ve kökten hangi yol üzerinden ulaşıldığı gösterilir. İnceleme sırasında bütün paketler belleğe yüklenmez.

[SQL cook taraması][cook], Asset Manager kuralları ve oyun tarafından bildirilen dinamik kökler ayrı kaynaklar olarak eklenebilir. Kapsanmayan platform, DLC, metinden üretilmiş yol veya okunamayan katalog varsa rapor bunu açıkça gösterir. Sonuç sınıfları **referans bulundu**, **incelenen köklerden erişilemedi**, **kapsam eksik** olur. Otomatik silme ve cook dışına çıkarma bu planın kapsamı dışındadır.

### Bütçe ve öncelik için karar eşiği

İlk aşamada motor önceliğini kullan. Aynı sahnenin karşılaştırılabilir soğuk ve sıcak koşularında arka plan işlerinin kritik isteği geciktirdiği doğrulanırsa sınırlı bir bekleme kuyruğu dene. Kritik, normal ve arka plan işleri için kapasite ayır. Eşit öncelikte geliş sırasını koru. Yaşlanan işleri yükselt, iptal edilen işi başlatma, süre sınırına kuyrukta geçen zamanı dahil et. Gönderilmiş bir işi daha yüksek öncelikle yeniden başlatma.

Bellek denetimine açık lease sayısı, benzersiz yol ve yaş ile başla. Boyutu bilinen kaynaklar için tahmini maliyeti ve **boyutu bilinmeyen** sayısını ayrı tut. Disk boyutu, CPU belleği ve GPU belleği farklı ölçümlerdir. Aşımda önce uyar, yeni isteğe bağlı ön yüklemeyi ertele. Etkin kullanım hakkını, SQL pin’ini veya Animation sayfasını zorla bırakma. Gerçek bellek etkisini [PerfSentinel bellek kaydıyla][memory] doğrula.

## 7. Uygulama sırası

| Adım | Değişiklik | Bir sonraki adıma geçme koşulu |
|---|---|---|
| **P0 · Ölçüm** | Eski API sözleşme testleri, sınıf için `TryResolve`, geliştirme derlemesinde senkron yükleme süresi ve sonucu. | Eski çağrıların zamanlaması korunur. Placement, geçiş ve GAS için ilk ölçüm kaydı alınır. |
| **P1 · Takipli yükleme** | İstek, öğe sonucu, lease ve oyun örneği başına yönetim. Önce C++ ve sahte yükleyici testleri, ardından Blueprint düğümü. | İptal ve zaman aşımı yarışları, iki PIE örneği ve sahip kaybı testleri geçer. |
| **P2 · Pilot** | Placement önizlemesine isteğe bağlı geçiş. Sonra Framework geçişlerinde iki ayrı grup. | Hızlı seçim ve eksik içerik senaryoları geçer. Boş geçişin zamanlaması ve mevcut hata kodları korunur. |
| **P3 · Araçlar** | Asset Inspector, `Extended.Status`, Debug koşusu ve PerfSentinel bağlantısı. | Takılı bir istek sahibine kadar izlenebilir. Araç kapatıldığında gözlemci ve gereksiz referans kalmaz. |
| **P4 · İçerik analizi** | Asset Registry taraması, dinamik kök sağlayıcıları ve paketleme raporu. | SQL kaynaklı bir ikon, paketleme kuralıyla gelen bir sınıf ve eksik taranan DLC doğru sınıflandırılır. |
| **Ölçüme bağlı** | Eşzamanlı istek sınırı, öncelikli kuyruk ve tahmini bellek bütçesi. | Aynı içerikte ölçülebilir bir sorun gösterilir. Deneme, zorunlu işlerin gecikmesini azaltırken diğer işlerin tamamlanmasını engellemez. |

### P0 için ilk değişiklik paketi

- [x] [Mevcut başlıkta][api] boş yol filtresini doğru tarif et ve sınıf için disk erişimsiz çözümlemeyi ekle.
- [x] Nesne ve sınıf `Resolve` çağrılarında ölçümü sadece senkron yola girince başlat. İlk günlük satırını koru, tekrarları sayaçta tut.
- [x] Boş liste, yalnız boş yol, önceden yüklenmiş nesne, eksik varlık ve sınıf çözümlemesi için test yaz. Aynı yolu iki kez yüklemeye zorlayan testte iki ölçüm ve en fazla bir günlük satırı doğrula.
- [x] Yerleşim pilotunda seçimden önizlemeye kadar geçen süreyi ve senkron girişimleri eski ve yeni yolda aynı verilerle ölç. [Karşılaştırma ve sınırları](#yerleşim-pilotu).
- [x] Bu aşamada SQL kapsamlarını, mevcut Blueprint pinlerini ve geçiş durum makinesini olduğu gibi bırak.

### Yerleşim pilotu

30 Aralık 2026'da Win64 üzerinde PlanTrial (UE 5.8.4) ve Stonehollow (UE 5.9.0) editörlerinde [PreviewComparison](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Placement/Tests/EGPlacementAssetTests.cpp) çalıştı. Değişiklikten önce alınmış bir kayıt yoktu. Her editörde aynı derlemede önce korunan eski yol (`bTrackPreviewAssets=false`), ardından takipli yol çalıştırıldı. Her iki yolda da bellekteki motor küpü ve varsayılan yüzey malzemesi kullanıldı.

| B seçimi → ilk hazır geometri | İlk (ms) | Sonraki 100 ölçümün medyanı (ms) | p95 (ms) | En uzun (ms) | Senkron girişim |
|---|---:|---:|---:|---:|---:|
| 5.8.4 eski yol | 0,280 | 0,251 | 0,345 | 0,715 | 0 |
| 5.8.4 takipli yol | 16,276 | 16,737 | 17,851 | 18,780 | 0 |
| 5.9.0 eski yol | 0,252 | 0,264 | 0,470 | 0,720 | 0 |
| 5.9.0 takipli yol | 15,984 | 16,777 | 18,130 | 23,132 | 0 |

Her A → B → kapat döngüsünde geçici bileşen silindi. Bekleyen istek, etkin lease ve tutulan yol sayıları başlangıç değerlerine döndü. Takipli yolda sonuç bir sonraki motor güncellemesinde teslim edildi. Aradaki süreye editörün güncelleme aralığı da giriyor. Ölçüm sırasında başka derlemeler çalışıyordu. NullRHI kullanıldığı için diskteki ilk yükleme, GPU ve önizlemenin ekrana geldiği an bu ölçümün dışında.

### Dosya yerleşimi

Yeni dosya adları öneridir. Uygulama, mevcut iki modülün içinde kalır.

```text
UnrealExtendedFoundation/Source/
├── ExtendedFoundation/
│   ├── Public/Assets/
│   │   ├── EFAssetLoading.h                mevcut yardımcılar
│   │   ├── EFAssetLoadTypes.h              öğe, sonuç, kimlik ve lease
│   │   ├── EFAssetLoadSubsystem.h          takipli C++ çağrıları
│   │   └── EFAsyncLoadAssetGroup.h         Blueprint düğümü
│   └── Private/
│       ├── Assets/                         motor bağlantısı, durum ve ölçüm
│       └── Tests/EFAssetLoadingTests.cpp   sözleşme ve yaşam döngüsü
└── ExtendedFoundationEditor/Private/
    └── Assets/                             Slate, geçmiş ve bağımlılık analizi
```

[Yeni API ekleme kuralına][version] göre ilk hedef 1.8.0 idi. Platform kuyruğu ve asenkron olay izleme değişiklikleri bu sürümü kullandığı için takipli varlık yönetimi **1.9.0** ile gelir.

## 8. Kabul testleri ve yayın kararı

### Tekrarlanabilir testler

Yeni `ExtendedFoundation.Assets.*` testleri için yükleyicinin özel uygulamasına denetlenebilir bir test alternatifi koy. Test, tamamlanma sırasını ve zamanı belirleyebilsin. Gerçek `FStreamableManager` davranışı ayrıca küçük, paketlenebilir test varlıklarıyla doğrulansın.

| Senaryo | Geçme koşulu |
|---|---|
| Eski ve yeni boş istek | Eski `Preload` boş handle döndürmeden önce geri çağrıyı çalıştırır. Yeni API’de kimlik sonuçtan önce alınır. |
| Hazır nesne, eksik yol, yanlış tip, yinelenen yol | Satırlar giriş sırasını korur. Yanlış tip gruptaki başka satırı bozmaz. Yükleme girişindeki benzersiz yol sayısı doğrulanır. |
| A ve B aynı yolu ister | A iptal edilir. B tamamlanır. B bırakılana kadar nesne geçerli kalır. |
| Zaman aşımıyla aynı turda geç yanıt | Tek terminal sonuç vardır. İkinci kullanıcı çağrısı ve unutulmuş lease yoktur. |
| Geri çağrı içinde yeni istek ve bırakma | İlk kayıt önceden çıkarılmıştır. Sonraki istek eski kimlikle kapatılamaz. |
| GC, harita değişimi, iki PIE örneği | Dünya kapsamı kapanır. Yaşayan oyun örneğinin açık kapsamı ve ikinci PIE örneği etkilenmez. Kapanan örnekte açık kayıt kalmaz. |
| Blueprint iptal ve düğüm imhası | Açık iptalde tek `Cancelled` hata pini. İmha sırasında sessiz temizleme. |
| SQL ile aynı yol | Foundation lease’i bırakıldığında SQL pin ve LRU sırası korunur. SQL kapsamı önce bırakılırsa açık Foundation lease’i geçerlidir. |
| Paketli Development / Shipping | Cook kapsamındaki nesne, Blueprint sınıfı ve eksik paket sınanır. Shipping’de ayrıntılı iz ve editör bağımlılığı yoktur. |

**Mevcut regresyon grupları** [LoadingScreen][loadingtests], [SQL Assets.Resolve][sqltest] ve [SQL Stress.Assets][sqlstress] ilgili eklentilerin etkin olduğu projelerde yeniden çalıştırılır. SQL bulunmayan bir Foundation projesi ayrıca derlenir. [PlanTrial][trialdocs] geçiş ve ölçüm için başlangıç sağlar. Placement ve SQL senaryoları, bu eklentilerin etkin olduğu ayrı test profillerini gerektirir.

### Performansı nasıl karşılaştıracağız?

1. Aynı platformda, aynı harita, içerik, derleme türü ve kamera ile önce mevcut sürümü sonra adayı çalıştır. İz seçeneklerini iki sürümde eşleştir.
2. İlk erişimi yeni süreçte, tekrarlanan erişimi aynı süreçte ölç. İşletim sistemi disk önbelleğinin temizlendiği varsayımını yapma.
3. Her seri için örnek sayısını, medyanı, p95’i ve en kötü süreyi kaydet. Kısa serilerde tekil ölçümleri de koru. Senkron çağrı süresiyle kare süresini aynı zaman çizgisinde karşılaştır. Düşük örnek sayısında p95 tek başına yayın kararı vermeye yetmez.
4. Kabul kararında hızlı seçim doğruluğunu, açık istek ve lease sayısını, senkron çağrı sayısını ve geçiş süresini birlikte değerlendir. Ölçümü olmayan alanı **ölçülmedi** olarak işaretle.

| Planlanan deney | İşlevsel eşik | Karşılaştırılacak ölçüm |
|---|---|---|
| 100 kez A → B → kapat | Eski seçime uygulanan sonuç 0, kapanışta açık istek ve lease 0 | Önizleme sırasında senkron çağrı sayısı 0, B’nin hazır oluş süresi |
| Eksik isteğe bağlı görselle geçiş | Zorunlu grup hazır olduğunda geçiş ilerler | Hazırlık p95, en uzun kare, varsayılan görsele geçiş sayısı |
| Aynı varlığı iki tüketicide açıp kapatma | Biri kapandığında diğeri görüntülemeyi sürdürür | Aktif lease ile benzersiz yol sayısının zaman içindeki değişimi |

**Yayın kararı** Her pilot mevcut yola geri dönebilecek şekilde ayrı etkinleştirilsin. Geçiş hatası, girdi kaybı veya açık kalan sahiplik görülürse ilgili tüketicinin geçişini durdur. İlk kod değişikliği yalnız P0 olsun. P0 sonucunda en yüksek maliyet başka bir tüketicide doğrulanırsa pilot sırası yeniden değerlendirilebilir.

[base]: https://github.com/ElderDeveloper/UnrealExtendedFramework/tree/6e1f620249e0cce5291dec8c1e0209dab4ce7036
[api]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Assets/EFAssetLoading.h#L26-L86
[impl]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Assets/EFAssetLoading.cpp#L7-L53
[build]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/ExtendedFoundation.Build.cs#L5-L31
[result]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Result/EFResult.h#L10-L51
[async]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Async/EFAsyncActionBase.h#L15-L97
[travel]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingTransitions.cpp#L212-L323
[pool]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Pool/EFObjectPoolSubsystem.cpp#L104-L155
[placement]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementSessionComponent.cpp#L77-L135
[gas]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedGAS/Source/UnrealExtendedGAS/EGASAbilitySystemComponent.cpp#L686-L702
[sqlcode]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedSQL/Source/ExtendedSQL/Private/ESQLAssets.cpp#L72-L254
[sqlcontract]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedSQL/Assets.md
[sqleditor]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedSQLGameplay/Docs/Editor.md#L57-L59
[animation]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedAnimation/Source/ExtendedAnimation/Private/Motion/EAnimPages.cpp#L159-L261
[debug]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedDebug/Source/ExtendedDebug/Private/EDbgPlaytest.cpp#L65-L89
[perf]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinel/PerfSentinelTelemetry.cpp#L119-L137
[loc]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Context/EELocalizationContextProviders.cpp#L379-L387
[pending]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Async/EFPendingCalls.h#L32-L72
[preview]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Placement/Preview/EGPlacementPreviewRenderer.cpp#L31-L117
[release]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingTransitions.cpp#L462-L476
[platform]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Platform/EFPlatformSubsystem.cpp#L521-L550
[save]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedSave/Source/ExtendedSave/Private/ESaveSubsystem.cpp#L1321-L1350
[status]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Status/EFServiceStatus.cpp#L25-L41
[inspector]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Docs/GameplayEventInspector.md
[trial]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/Tests/PluginPlans/Trial/Source/PlanTrial/PlanTrial.cpp#L63-L108
[cook]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedSQL/Cooking.md
[memory]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedPerfSentinel/README.md#L38-L46
[version]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/EFFoundationVersion.h#L5-L20
[loadingtests]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedFramework/Source/UnrealExtendedFramework/Tests/EFLoadingTransitionTests.cpp
[sqltest]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedSQL/Source/ExtendedSQL/Private/Tests/ESQLAssetsTests.cpp
[sqlstress]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedSQL/Source/ExtendedSQL/Private/Tests/ESQLStressAssetsTests.cpp
[trialdocs]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/Tests/PluginPlans/README.md
[ghost]: https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/6e1f620249e0cce5291dec8c1e0209dab4ce7036/UnrealExtendedGameplay/Docs/Placement.md#L91-L91
