# Foundation içinde merkezi olay sistemi

**Durum** · Foundation 1.18 ile Save dışındaki 18 eklentiyi yeniden inceledik. Ortak katalog, mevcut dört Save kanalını da içeren 91 tipli mesaj ve üç sinyalden oluşuyor. İşaretli kutuların yanında çalıştırılan kontrol yer alıyor. Unreal Engine, SDK, cihaz ve paket doğrulaması bekleyen kutular açık.

[Geçiş kılavuzu](MessageMigration.md) · [Doğrulama kaydı ve eklenti testleri](MessageVerification.md) · [Kanal envanteri](../../Tests/PluginPlans/events.txt)

**Başlangıç noktası** · [`main` · `240ab40a`](https://github.com/ElderDeveloper/UnrealExtendedFramework/tree/240ab40a8d4eb28fabfa00330b18cd393a6c0602) · Foundation 1.15.0 · 19 eklenti · UE 5.6, 5.8 ve 5.9

[Mevcut API](../README.md#message-bus) · [Uygulama planı](#uygulama-plani) · [19 eklentinin geçişi](#eklenti-gecisi) · [Yayın koşulları](#yayin-kosullari)

## 1. Hedef ve örnek akış

Oyundaki bütün eklentiler, diğer sistemlerin bilmesi gereken olayları aynı **`UEFMessageSubsystem`** üzerinden duyuracak. Oyun geliştiricisi tek bir kanalı, kanal ağacını veya kendi oyun örneğindeki tüm yayınları dinleyebilecek. Tasarımcı aynı olayın kaynağını ve sonuçlarını **Gameplay Event Inspector** içinde takip edebilecek.

```mermaid
flowchart LR
    Producers["Oyun kodu ve eklentiler"] -->|Tek yayın| Bus["Foundation · UEFMessageSubsystem"]
    Catalog["Kanal kataloğu"] -.->|Tip ve yetki denetimi| Bus
    Bus --> Listeners["C++ ve Blueprint dinleyicileri"]
    Bus -->|İzinli alanlar| Analytics["Foundation Analytics"]
    Bus -.->|Yerel iz| Trace["EFGameplayTrace"]
    Tools["Editör ve süreç tanılaması"] -.-> Trace
    Trace --> Inspector["Gameplay Event Inspector ve Debug"]
```

### Örnek · Bir oyuncu sandık açıyor

1. Gameplay, sunucuda tamamlanan etkileşim için `Extended.Message.GameplayAction` kanalına bir `FEFGameplayAction` gönderir. `ActionTag = Extended.Action.InteractionCompleted`, `SourceTags = {Interaction.OpenChest}`. Son etiket projede tanımlanır.
2. [Quest yönlendirmesi](../../UnrealExtendedQuest/Actions.md) ilk eşleşen kuralı uygular. Yalnızca ilgili oyuncunun görevi ilerler. Diğer dinleyiciler aynı eylemi bağımsız olarak gözlemleyebilir.
3. Oyun ödül vermeyi seçerse SQL Gameplay işlemini başlatır. İlk başarılı işlem ödül sonucunu duyurur. Aynı makbuzla tekrar deneme ikinci bir ödül üretmez.
4. Inspector tek zincirde eylemi, mesajı alan dinleyici sayısını, görev kararını ve ödül sonucunu gösterir. Başarıyla yayımlanan bir mesajın hiçbir görevi ilerletmemesi geçerli bir sonuçtur.

**Kabul örneği** · Bir tamamlanan etkileşim, bir görev ilerlemesi, bir ödül. İptal edilen etkileşimde üçü de sıfır. Aynı makbuz tekrar sunulursa ödül sayısı bir kalır. Inspector kapalıyken de aynı oyun sonucu alınır.

## 2. Başlangıç yapısı ve değişiklik sınırı

| 1.15 davranışı | 1.16 kapsamı |
|---|---|
| [Mesaj sistemi](../Source/ExtendedFoundation/Public/Messages/EFMessageSubsystem.h) her `GameInstance` için bir örnek oluşturur. `FGameplayTag` kanalı belirler, `FInstancedStruct` olay verisini taşır. | Aynı sınıf ve aynı dağıtım yolu üzerinde kanal kataloğu, yayın doğrulaması ve kaynak bilgisi eklenecek. |
| [Dağıtım](../Source/ExtendedFoundation/Private/Messages/EFMessageSubsystem.cpp) oyun iş parçacığında eşzamanlıdır. Tam kanal önce, üst kanallar sonra işlenir. `OnAnyMessage` dinleyicilerden sonra çağrılır. | C++ ve Blueprint, aynı yayını aynı sırayla görecek. İç içe yayınlarda üst olay bağı korunacak. |
| [Blueprint](../Source/ExtendedFoundation/Public/Messages/EFMessageLibrary.h) kanal dinleme, yayın, sayaç ve geçmiş sunar. Son 64 kayıtta kanal, veri tipi, zaman ve teslim sayısı bulunur. | Tüm mesajları dinleyen iptal edilebilir bir düğüm, kanal arama, tip denetimi ve açıklamalı hata sonuçları eklenecek. |
| [Oyun eylemleri](../Source/ExtendedFoundation/Public/Messages/EFGameplayAction.h) yetki denetimli özel bir sözleşmedir. [İzleme](../Source/ExtendedFoundation/Public/Messages/EFGameplayTrace.h) asenkron devamları ve oyun denemelerini ilişkilendirir. | Mevcut eylem ve iz kimlikleri korunacak. Genel mesajlar da Inspector'da izlenebilecek. |
| [Analytics](../Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp) seçilen üst kanalları `PartialMatch` ile dinler. [Varlık tanılaması](../Source/ExtendedFoundation/Private/Assets/EFAssetDiagnostics.cpp) kendi ayrıntılı olaylarını üretir. | Analytics her izinli yayını bir kez kaydedecek. Varlıkların oyun açısından anlamlı sonuçları ortak akışa bağlanacak. Ayrıntılar [Asset Inspector](AssetManagement.md) üzerinden açılacak. |

### Hangi olay nereye gider?

| Durum | Karar |
|---|---|
| Başka sistemlerin tepki verebileceği bir sonuç | Durumu kesinleştiren kod bir kez yayımlar. Örneğin lobiye girme, oyuncunun görev tamamlaması veya yüklemenin sonuçlanması. |
| Bir işlem talebi, sorgu veya tek çağrıyı tamamlayan yanıt | İşlemi yürüten sistemin API’si, dönüş değeri, geri çağrısı veya RPC’si korunur. Kesinleşen sonuç gerekiyorsa ayrıca olay olarak duyurulur. |
| Yerel UI bağı, animasyon adımı, ses örneği, her karede çalışan ölçüm | Yerel kalır. Diğer eklentilerin ihtiyacı olan anlamlı durum değişiklikleri yayımlanır. |
| Kalıcı SQL akışı, onay, tekrar deneme veya oyun durumu | İlgili sistem saklar ve doğrular. Geç katılan tüketici önce güncel durumu sahibinden okur. Mesaj geçmişinden oyun durumu kurulmaz. |
| Editör işlemi veya `GameInstance` bulunmayan süreç olayı | Foundation bu kaydı editör veya süreç kapsamıyla işaretler. Rastgele bir PIE dünyasına gönderilmez. |

Bu ayrım **tek yayın noktası** ilkesini korur. Her ortak sonuç için tek bir yayıncı seçilir. Eski Blueprint ve C++ delegeleri uyumluluk için aynı kesinleşmiş sonucu alabilir. Aynı tüketici iki yola birden bağlanmaz. Ayrı bir olay eklentisi, ikinci bir dağıtıcı veya global oyun kuyruğu açılmaz.

## 3. Kanal sözleşmesi

[Modül sınırları](../../ARCHITECTURE.md#layers) korunur. Foundation ortak tipleri ve kayıt API'sini sağlar. Bir eklentiye özgü veri tipi o eklentide kalır. Foundation hiçbir tüketici eklentisinin modülünü yüklemek zorunda kalmaz. Projeler kendi `Game.*` kanallarını aynı API ile ekleyebilir.

Her kayıt için aşağıdaki bilgiler aranır. Örnek, mevcut bir kanalın katalog kaydıdır.

| Alan | Örnek ve kural |
|---|---|
| Kanal ve sahip | `Extended.Message.GameplayAction` · Foundation. Aynı kanalın ikinci bir sahibi olamaz. |
| Veri sözleşmesi | `FEFGameplayAction` · sürüm 1 · veri zorunlu. Alt tür ve boş veri kabulü açıkça belirlenir. |
| Yayın yetkisi | Sunucuda veya tek oyunculu oyunda, geçerli dünya ve yetkili `Instigator` ile. |
| Kapsam | İlgili oyun örneği. Dünya, oyuncu ve hedef kitle kontrolü alıcıda da yapılır. |
| Taşıma | Varsayılan yerel teslim. Bu eylem kanalı ağdan doğrudan yayıma kapalıdır. |
| Gözlem | İzinli alanlar, gizleme kuralı, geçmiş ve Analytics izni ayrı belirtilir. Ham aktör referansları kaydedilmez. |
| Örnek ve test | `InteractionCompleted` bir **eylem etiketi**dir. Dinleyici `Extended.Message.GameplayAction` kanalına bağlanır ve veri içindeki `ActionTag` alanını seçer. |

Yeni kanal adları için `Extended.<Alan>.<Olay>`, proje içeriği için `Game.<Alan>.<Olay>` önerilir. Mevcut etiketler korunur. Örneğin `Extended.Platform.Lobby` üzerinde `PartialMatch` ile bütün lobi olayları alınır. `Extended.Action.*` etiketleri için ikinci bir yayın oluşturulmaz.

**İz kimlikleri** · Yayın kimliği tek bir yerel teslimi, zincir kimliği ilişkili işleri, üst yayın kimliği doğrudan nedeni gösterir. Aynı olaydan başlatılan iki asenkron işlemin `Operation` değerleri farklıdır. Yeniden denemelerde iş sahibinin makbuzu veya `PublisherId + Sequence` kullanılır. İz kimlikleri kalıcı işlem anahtarı olarak kullanılmaz.

<a id="uygulama-plani"></a>

## 4. Uygulama planı

İlk çalışan örnek P1.6’daki lobiye katılım mesajıdır. Önce bu akışı C++, Blueprint ve Inspector üzerinden doğrula. Diğer eklentilerde aynı yolu kullan. Her kutunun yanına geçen testin adını ve doğrulama kaydının bağlantısını ekle. Geçici C++ kontrolleri yalnız motor bağımlılıklarından ayrılabilen davranışları doğrular. Çalıştırılamayan motor veya cihaz testlerinin kutusu açık kalır.

### P0 · Envanter ve başlangıç ölçümleri

- [x] **P0.1** Tüm `.uplugin` dosyalarını ve bunların tanımladığı modülleri tara. Her ortak yayın, delegate, SDK bildirimi ve dinleyici için kaynak dosyayı, sorumlu modülü, veri tipini, dinleyicileri, iş parçacığını ve kapsamı kaydet. Yerel kalacak her yolun gerekçesini ekle. [event_inventory.py](MessageVerification.md#offline)
- [ ] **P0.2** [Mesaj testlerini](../Source/ExtendedFoundation/Private/Tests/EFMessageTests.cpp) ve [iz testlerini](../Source/ExtendedFoundation/Private/Tests/EFGameplayTraceTests.cpp) geçiş öncesi çalıştır. Sandık, lobi, yükleme ve hesap değişimi için yayın sırasını, gerçek durum değişimlerini ve tekrar sayılarını örnek kayda al.
- [x] **P0.3** Aynı donanım ve derlemede iz kapalı/açık, boş/küçük/büyük veri ve 0/1/32 dinleyiciyle süre, tahsis, tepe bellek ve kayıp sayılarını ölç. Sonuçla birlikte kabul edilecek gerileme sınırlarını kaydet. [Taşınabilir C++ ölçümü](MessageVerification.md#bench)

### P1 · Foundation çekirdeği

- [x] **P1.1** Kataloğu `ExtendedFoundation` içinde tanımla. Native etiketleri ve proje kayıtlarını yüklenme sırasından bağımsız doğrula. Aynı tanımın tekrar kaydı güvenli olsun. Çelişen sahip, tip veya sürüm ilk tanımı değiştirmesin. Modül kapanışında kayıtları ve tip referanslarını bırak. [C++20 sözleşme ve kaldırma](MessageVerification.md#offline)
- [x] **P1.2** Eski `BroadcastMessage`, yeni sonuç döndüren yayın API'si ve `PublishFrom` çağrılarını tek bir doğrulama ve teslim yolunda birleştir. Geçersiz etiket, eksik veri, yanlış tip, yanlış dünya ve yetkisiz çağrı hiçbir dinleyiciye ulaşmasın. Dinleyicisiz geçerli yayın ile reddedilen yayın ayırt edilsin. [C++20 yayın doğrulaması](MessageVerification.md#offline)
- [x] **P1.3** Mevcut proje kanallarını uyumluluk kipinde çalıştır. Kayıtsız proje kanallarını geliştirme sırasında raporla ve proje bazında sıkı denetim sun. Kayıtlı ve korumalı kanallar genel C++ veya Blueprint yayınıyla denetimi atlayamasın. [C++20 sıkı denetim ve yetki](MessageVerification.md#offline)
- [x] **P1.4** Tam kanal ve üst kanal sırasını, aynı kanaldaki kayıt sırasını, tip filtresini ve 16 seviyelik iç içe çağrı sınırını koru. Geri çağrıda eklenen dinleyici sonraki yayında çalışsın. Silinen veya sahibi yok olan dinleyici tekrar çağrılmasın. [C++20 sıra ve yeniden giriş](MessageVerification.md#offline)
- [ ] **P1.5** Arka planda çalışan eklenti, sonuç verisini kopyalayıp oyun iş parçacığına aktarsın. Kapanmış oturum, değişen kullanıcı, iptal edilmiş istek veya geçersiz dünya için bekleyen işi düşür. İki PIE örneğinin birbirini duymadığını göster.
- [ ] **P1.6** İlk geçişi `Extended.Platform.Lobby.MemberJoined` ile dene. Bir üyelik değişiminde tam kanal, üst kanal ve tüm mesaj gözlemcisi birer çağrı alsın. Aynı üye listesi yenilendiğinde yeni katılım üretilmesin.

### P2 · C++ ve Blueprint kullanımı

- [x] **P2.1** Dinleyiciye gerçek kanal, veri tipi ve kaynak bağlamını birlikte sun. Var olan `RegisterListener<T>`, `FEFMessageListenerHandle::Unregister` ve `OnAnyMessage` imzalarını koru. Aynı yayın sırasında dinleyici kendini iki kez kaldırdığında güvenli biçimde devam et. [C++20 bağlam ve abonelik](MessageVerification.md#offline)
- [ ] **P2.2** [Mesaj kütüphanesine](../Source/ExtendedFoundation/Public/Messages/EFMessageLibrary.h) **Listen For Any Message** düğümünü ekle. Yalnızca bağlı oyun örneğinden, dinleyici sayısından bağımsız olarak her yayın için bir bildirim alsın. Düğümü iptal etme, dünya kapanışı ve sahip nesnenin silinmesi aboneliği sonlandırsın.
- [ ] **P2.3** Blueprint editöründe kanal seçildiğinde beklenen yapıyı, yayın yetkisini ve boş veri iznini göster. Sabit tip uyuşmazlığını derlemede, dinamik uyuşmazlığı çalışma anında raporla. Eski düğümlerle hazırlanmış örnek Blueprint'i pin kaybı olmadan derle.
- [ ] **P2.4** Bir proje örneğinde `Game.Combat.EnemyKilled` mesajını C++ ve Blueprint'ten ayrı ayrı gönder. Tam kanal, `Game.Combat` üst kanalı ve tüm mesaj dinleyicisini göster. Aynı öldürme için Quest'in standart eylem yolunu da kullanan projelerde tek yayın sözleşmesi seç.

### P3 · Tek gözlem akışı, geçmiş ve Analytics

- [x] **P3.1** [İz bağlamını](../Source/ExtendedFoundation/Private/Messages/EFGameplayTrace.cpp) genel mesajlara genişlet. Mesaj girişinde yayın kimliğini ayır, teslim sonunda dinleyici sayısını tamamla. İç içe yayında önce tamamlanan alt olay doğru üst olaya bağlansın. `FEFGameplayAction` iki zincir açmasın. [C++20 iç içe yayın](MessageVerification.md#offline)
- [ ] **P3.2** `Capture`, `FContinuation` ve `FScope` ile oyun örneği, dünya, koşu, deneme ve adımı asenkron sınırlarda koru. Aynı anda iki PIE penceresinde başlayan işler ters sırada bittiğinde bağlamlar karışmasın. İz kapalıyken kimlik üretimine bağlı oyun kararı olmasın.
- [ ] **P3.3** [Gameplay Event Inspector](GameplayEventInspector.md) içine kanal ağacı, kaynak eklenti, yayıncı sınıfı, veri tipi, dünya, oyuncu kapsamı, sonuç ve zincir filtreleri ekle. Reddedilen yayın, teslim edilen mesaj ve durum değişimi ayrı görünsün. Editör/süreç kayıtları açıkça ayrıştırılsın.
- [ ] **P3.4** Son 64 mesaj özetini ve mevcut Blueprint okumasını koru. Inspector’da 4.096, Debug oyun denemesinde 1.024 satır ve JSON dosyasında 16 MiB sınırlarını aşan örneklerle kayıp sayacını test et. Eski v1 JSON açılabilsin. Yeni alanlar için sürümlü okuma/yazma ve bozuk dosyada önceki görünümü koruyan test ekle. Geçmiş açmak hiçbir olayı tekrar yayımlamasın.
- [ ] **P3.5** Analytics için `ForwardedMessageChannels` içinde yinelenen ve iç içe kökleri birleştir. Aynı yayın bir kez, arka arkaya aynı içerikle yapılan iki gerçek yayın iki kez kaydedilsin. Analytics çıktısı yeniden yayımlanarak döngü başlatmasın.
- [ ] **P3.6** Geçmiş, dışa aktarım ve Analytics için ayrı alan izinleri uygula. Hesap kimliği, token, davet sırrı, özel içerik ve ham nesne referanslarını varsayılan olarak saklama. Sentetik hassas değerlerin günlük, JSON ve hedef kayıtlarına sızmadığını doğrula. `OnEventRecorded` gözlemiyle hedefe teslim sayılarını ayrı ölç.

<a id="eklenti-gecisi"></a>

### P4 · 19 eklentinin geçişi

**1.18 uygulaması** · [27 yeni kanal](MessageMigration.md#upgrading-an-existing-project) eklendi. `RegisterListenerFrom` bir oyun örneğinde aynı sınıftan birden çok yayıncıyı ayırt eder. Görev direktifleri ve izleyicileri, cihaz profilleri ve simgeler, ses cihazı ve sesli sohbet ayarları, yükleme sunumu, PlayFab oturum analizi ve Firebase dinleyicileri kendi kaynaklarına bağlanır. Eski sürümlere yönelik yerel abonelikler yalnızca merkezi yol kullanılamadığında devreye girer. Firebase'de ortak yayın kapalıyken özel geri çağrılar sürer.

- [x] Kaynak ve dinleyici ömrünü, iç içe yayını ve ayrık oyuncu iletimini bağımsız C++ denemesinde doğrula. [Doğrulama kaydı](MessageVerification.md#foundation-118)
- [x] Kalan uyumluluk aboneliklerini envantere ekle ve bağımsız etiket dağıtıcılarının yeniden eklenmesini denetle. `test_event_inventory.py` geçti.
- [x] 19 eklentili denemeyi hazırla ve 94 sözleşmeyi beklenen kanallarla karşılaştır. `integration.py prepare` geçti.
- [ ] Editörde canlı kataloğu, ağ üzerinden bölünmüş ekranı, sağlayıcıları ve paketlenmiş oyunu doğrula.

**1.17 uygulaması** · [22 yeni kanal](MessageMigration.md#foundation-117) ile birlikte oyuncu sunumu, yetkili görev izleyicileri ve PlayFab oturum analizi ortak olaylara bağlandı. Steam ve EOS arayüz bildirimleri Foundation üzerinden tek kanala gider. SQL Gameplay profil kapanışı sırasında açılan yeni oturumu korur. PerfSentinel ve Atlassian süreç kayıtlarını ortak izde tutar. Save mevcut dört kanalını kullanır.

[PlanTrial katalog testi](../../Tests/PluginPlans/PlanTrialCatalog.cpp) tüm eklentileri aynı editörde denetler. Projeyi hazırlama adımı geçti. Aşağıdaki kabul kutuları için ilgili Unreal testinin veya cihaz kontrolünün sonucu gerekir.

Önce Foundation ve mevcut yayıncılar, ardından oyun sistemleri, çevrimiçi sağlayıcılar ve araçlar taşınır. Her satırdaki örnek, ilgili eklenti için **asgari kabul testidir**. Kutuyu kapatmak için P0 envanterindeki bütün ortak olaylar taşınmış, tüketiciler tek yola bağlanmış ve kalan yerel çağrıların gerekçeleri incelenmiş olmalı.

#### Ortak hizmetler ve oyun akışı

- [ ] **P4.01 · [UnrealExtendedFoundation](../Source/ExtendedFoundation/Public/Platform/EFPlatformMessages.h)** — Platform ve lobi mesajlarını kataloğa al. `bBroadcastMessages` kapalıyken sıfır yayın bekle. [Takipli varlık isteklerinde](../Source/ExtendedFoundation/Private/Assets/EFAssetLoadSubsystem.cpp) oturum ve istek kimliğiyle tek sonuç üret. Ayrıntılı `OnAssetEvent` akışını Asset Inspector ve Debug için koru. Genel gözlemci açmak her yüklemede ayrıntılı nesne listesi oluşturmasın.
- [ ] **P4.02 · [UnrealExtendedFramework](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingTransitions.cpp)** — Yükleme aşaması ve bitişini `SetPhase` ve `FinishTransition` içinde tek kaynaktan duyur. Native ve Blueprint delegeleri ikinci kez yayın yapmasın. A'nın bitiş dinleyicisi B'yi başlattığında A bir kez bitsin, B etkin kalsın. Ayarlar ve oyuncu sunumu için de yalnız kesinleşen değişimleri bağla.
- [ ] **P4.03 · [UnrealExtendedGameplay](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/InteractionSystem/EGInteractionSystemComponent.cpp)** — Etkileşim ve [yerleştirme](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementCommitHandler.cpp) için `PublishFrom` yolunu koru. Bir başarılı işlemde bir onaylı eylem, iptal, tahmin veya `LocalOnly` etkileşiminde sıfır eylem bekle. Yerleştirme oturum mesajlarını başarı olarak sayma.
- [ ] **P4.04 · [UnrealExtendedGAS](../../UnrealExtendedGAS/Source/UnrealExtendedGAS/EGASAbilitySystemComponent.cpp)** — `HandleAbilityCommitted` içindeki yetkili yayını kaydet. İki kaynak etiketi olan tek yetenek bir `AbilityCommitted` üretsin. İstemci tahmini ve yetenek bitiş delegeleri bu sayıyı artırmasın.
- [ ] **P4.05 · [UnrealExtendedQuest](../../UnrealExtendedQuest/Source/UnrealExtendedQuest/EGQuestActionRoutes.cpp)** — `FEFGameplayAction` dinleyicisini, ilk eşleşen rota kuralını ve oyuncu/paylaşımlı hedef ayrımını koru. Görev değişimini işlem kesinleşince duyur. Rota değişiminde eski abonelik kalksın. Aynı yayıncı ve sıra tekrar geldiğinde ilerleme ikiye katlanmasın.
- [ ] **P4.06 · [UnrealExtendedAnimation](../../UnrealExtendedAnimation/Source/ExtendedAnimation/Private/EAnimSubsystem.cpp)** — Paylaşılan animasyon işaretlerini ve bitiş sonuçlarını oynatma kimliğiyle aktar. `OnStep` yerel kalsın. A'nın ilk işareti aynı yuvada B'yi başlatırsa A bir kez iptal edilsin, eski oynatmanın kalan işaretleri B'ye ulaşmasın.

#### Veri ve kalıcı işlemler

- [ ] **P4.07 · [UnrealExtendedSQL](../../UnrealExtendedSQL/Source/ExtendedSQL/Private/ESQLSubsystem.cpp)** — `Extended.SQL.Ready` ve `Extended.SQL.Closed` kanallarını `FESQLSessionEvent` ile kaydet. [Kalıcı okuyucunun](../../UnrealExtendedSQL/Source/ExtendedSQL/Private/ESQLEvents.cpp) `Subscribe` ve `Confirm` sözleşmesini koru. Mesaj teslimi imleci ilerletmesin. Yeniden açıldığında yalnız onaysız sayfa tekrar gelsin.
- [ ] **P4.08 · [UnrealExtendedSQLGameplay](../../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGAlarm.cpp)** — Hazır/kapanmış oturumları profil ve kapsam üzerinden dinle. A profiline iki hazır bildirimi ve bir kapanış geldiğinde tek alarm kurulup kaldırılsın, B değişmesin. Ödül ve envanter bildirimlerini ilk başarılı işlemle sınırla. Tekrar yanıtı ilk işlem gibi işlenmesin.
- [ ] **P4.09 · [UnrealExtendedSave](../../UnrealExtendedSave/Source/ExtendedSave/Private/ESaveSubsystem.cpp)** — Geçişi Foundation tarafında mevcut `Extended.Save.*` ve `FESaveMessage` sözleşmesiyle doğrula. `Saving`, `Saved`, `Loaded` ve `SlotsChanged` ayrımını, başarısız sonucu, yedekten dönüşü ve kapalı yayın ayarını test et. Slot adı kayıtlara çıkmasın. Save kodu, dosya biçimi ve eşitleme akışı değişmeden kalır.

#### Çevrimiçi hizmetler ve Analytics

Ortak platform sonuçlarını [Platform](../Source/ExtendedFoundation/Private/Platform/EFPlatformSubsystem.cpp) ve [Lobby](../Source/ExtendedFoundation/Private/Platform/EFLobbySubsystem.cpp) yayımlar. Sağlayıcı, kendine özgü ve oyun için gerekli sonuçları kendi kanalında duyurur. Bir SDK geri çağrısını ve ondan üretilen ortak sonucu iki ayrı başarı olarak kaydetme.

- [ ] **P4.10 · [UnrealExtendedSteam](../../UnrealExtendedSteam/Source/UnrealExtendedSteam/Platform/ESteamPlatformProvider.cpp)** — Başarım ve skor işlemlerini Foundation üzerinden izle. Steam ana sağlayıcı, EOS ek hedef olduğunda iki başarılı yazım tek ortak bildirim üretsin. Yalnız ek hedefin başarısı ana işlemi başarılı göstermesin. [`AlsoSendTo` testini](../Source/ExtendedFoundation/Private/Tests/EFPlatformTests.cpp) genişlet.
- [ ] **P4.11 · [UnrealExtendedEOS](../../UnrealExtendedEOS/Source/UnrealExtendedEOS/Platform/EEOSPlatformLobbies.cpp)** — `HandleInviteAccepted` sonucunu mevcut Foundation lobi akışında tut. Davet alınması, kabulü ve lobiye giriş ayrı durumlardır. Farklı bir lobi için geçerli kabul tek `InviteAccepted` üretsin. Giriş başarısızsa `Entered` oluşmasın.
- [ ] **P4.12 · [UnrealExtendedDiscord](../../UnrealExtendedDiscord/Source/ExtendedDiscord/Private/EDiscordSubsystem.cpp)** — Katılma isteğini tek kaynaktan, davet sırrını taşımadan duyur. `OnJoin` ile doğrudan teslim ve `TakePendingJoin` üzerinden sonradan tüketme yollarını ayrı test et. Aynı davet iki kez işlenmesin. İstek tek başına lobiye giriş üretmesin.
- [ ] **P4.13 · [UnrealExtendedMeta](../../UnrealExtendedMeta/Source/ExtendedMeta/Private/EMetaSubsystem.cpp)** — `Receive` içindeki `Extended.Meta.State` ve `FEMetaStateChange` sözleşmesini kullan. `OnStateChanged` uyumluluk delegesinden tekrar yayınlama. Sahte sağlayıcıdan bir geçerli durum tek bildirim, tanınmayan tür sıfır bildirim üretsin.
- [ ] **P4.14 · [UnrealExtendedFirebase](../../UnrealExtendedFirebase/Source/ExtendedFirebase/Public/Core/EFBSubsystemBase.h)** — `BroadcastFirebaseMessage` ile gönderilen [mevcut etiketleri](../../UnrealExtendedFirebase/Source/ExtendedFirebaseShared/Private/EFBTags.cpp) kaydet. [Remote Config](../../UnrealExtendedFirebase/Source/ExtendedFirebase/Private/EFBRemoteConfigSubsystem.cpp) iki dinleyiciye rağmen `z, mode, z` için tek `Updated` ve sıralı `mode, z` listesi üretsin. Aktivasyon ayrı kalsın.
- [ ] **P4.15 · [UnrealExtendedPlayFab](../../UnrealExtendedPlayFab/Source/UnrealExtendedPlayFab/Analytics/EPFAnalyticsSinkSubsystem.cpp)** — Foundation Analytics hedefinin aldığı olayı ayrıca `WriteEvents` ile gönderen tüketicileri temizle. Sahte hedefte bir eylem için tek mantıksal kayıt ve doğru oturum bekle. Ağ tekrarlarında ilk olay kimliğini koru. Sağlayıcıya özgü oturum değişimlerini ayrı bildir.
- [ ] **P4.16 · [UnrealExtendedAnalytics](../../UnrealExtendedAnalytics/Source/ExtendedAnalytics/Private/EAStudioSubsystem.cpp)** — `ForwardedMessage`, `Helper` veya `External` sahipliğini Foundation ile aynı kanal eşleştirmesinden çöz. Çakışan sahipleri raporla. Üst ve alt kanal birlikte seçildiğinde tek kayıt oluşsun. [Hesap veya izin değişiminde](../../UnrealExtendedAnalytics/Docs/Recording.md) önceki hesaba ait bekleyen kayıt yeni hesaba yazılmasın.

#### Geliştirici araçları

- [ ] **P4.17 · [UnrealExtendedDebug](../../UnrealExtendedDebug/Source/ExtendedDebug/Private/EDbgPlaytest.cpp)** — F10 Messages görünümü ve `--gameplay-trace` kaydı Foundation'ın ortak geçmişini ve izini kullansın. Doğru oyun örneğini, koşuyu ve adımı filtrele. `--asset-trace` bağımsız çalışsın. Komut argümanları kaydedilmesin, sunucuda çalışan tek komut ikinci bir istemci kaydı üretmesin.
- [ ] **P4.18 · [UnrealExtendedPerfSentinel](../../UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinel/PerfSentinelTraceController.cpp)** — Kayıt başlangıcı, duruşu ve [analiz sonucunu](../../UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinel/PerfSentinelAnalysisManager.cpp) süreç kapsamında ayır. `OnCaptureActiveChanged(false)` sonrasında çıktı doğrulanmadan başarı gösterme. İki PIE örneğinde tek süreç kaydı, iptalde başarı sayısı sıfır olsun. Ayrıntılı kare verisi PerfSentinel'de kalsın.
- [ ] **P4.19 · [UnrealExtendedAtlassian](../../UnrealExtendedAtlassian/Source/UnrealExtendedAtlassian/ExtendedAtlassianClient.cpp)** — Ortak istemcinin bağlantı ve istek sonuçlarını kimlik, içerik ve serbest hata metni olmadan editör/süreç kapsamında gözlemle. Aynı kimlik doğrulama durumu yenilendiğinde ikinci durum değişimi oluşmasın. Yeniden denemeyle sonuçlanan tek işlem bir nihai sonuç ve sıfır PIE oyun mesajı üretsin.

### P5 · Çok oyunculu kullanım ve isteğe bağlı ağ aktarımı

- [ ] **P5.1** Varsayılan yerel teslimi sunucu, iki istemci ve bölünmüş ekranda doğrula. İstemci isteği mevcut yetkili API üzerinden sunucuya gitsin. Sunucu doğrulayıp sonucu yayımlasın. İstemci tahmini, geçersiz aktör ve başka dünyaya ait hedef görev ilerletmesin.
- [ ] **P5.2** Ağ aktarımını kullanacak projeler için ayrı açılan bir seçenek sun. Yalnız açıkça izin verilmiş, sürümlü ve boyutu sınırlı sonuçları oyunun sahipli bağlantısı üzerinden ilgili alıcıya taşı. Ham `FInstancedStruct`, keyfî etiket veya UObject taşınmasın. İzin verilmeyen kanal, sürüm, hedef ve aşırı gönderim reddedilsin.
- [ ] **P5.3** Mevcut replike durumdan üretilen yerel bildirimle ağdan gelen aynı sonucun çift işlenmesini önle. Sunucuya geri yansımayı, listen server'da çift teslimi, kopup yeniden bağlanmayı ve geç katılımı dene. Ağ seçeneği kapalıyken mesaj sisteminin ürettiği ağ trafiği sıfır olsun.

<a id="yayin-kosullari"></a>

### P6 · Otomasyon, uyumluluk ve yayın

- [x] **P6.1** [PlanTrial](../../Tests/PluginPlans/validate.py) ve [bütünleştirme](../../Tests/PluginPlans/integration.py) listelerine `ExtendedFoundation.Messages.Routing`, `ExtendedFoundation.Messages.Reentrancy` ve yeni sözleşme testlerini ekle. Eksik, atlanmış, yinelenmiş veya hatalı sonuç içeren raporlarda doğrulama başarısız olsun. [test_integration ve test_validate](MessageVerification.md#offline)
- [x] **P6.2** [Çevrimdışı CI](../../.github/workflows/extended-checks.yml) içinde katalog ve çağrı envanterini denetle. Sahipsiz kanal, uyuşmayan veri tipi, aynı sonuç için ikinci yayıncı, ikinci genel dağıtıcı veya envanterde eksik eklenti bulunduğunda CI başarısız olsun. Dinamik davranışı motor testleriyle ayrıca kanıtla. [test_event_inventory](MessageVerification.md#offline)
- [ ] **P6.3** [Sandık denemesinde](../../Tests/PluginPlans/Chest/PlanTrialChest.cpp) iki rakip talep, bir kazanan ve yinelenen makbuz kullan. `ChestTrial.json` içinde eylemden ödüle kadar doğru zinciri, tek ödülü ve doğru oyuncuyu doğrula. İzin kapatılması, geç sonuç ve eksik iz için ayrı olumsuz testler ekle.
- [ ] **P6.4** UE 5.6, 5.8 ve 5.9'da Foundation'ı tek başına, ardından PlanTrial ve genişletilmiş eklenti kümelerini derle. [Bütünleştirme projesi](../../Tests/IntegratedVerification.md) dışındaki eklentileri kendi test projelerinde kapsa. Sahte sağlayıcı, gerçek SDK ve cihaz sonuçlarını ayrı kaydet.
- [ ] **P6.5** Her hedef motor sürümünde Editor, paketli Development ve Shipping çalıştır. Shipping'de oyun mesajları çalışsın. Ayrıntılı iz, geliştirici kayıtları ve editör bağımlılıkları bulunmasın. [Shipping denetimine](../../Tests/PluginPlans/check_shipping.py) bu kontrolleri ekle.
- [ ] **P6.6** P0 ölçümlerini tekrarla. Süre dağılımını, tahsisleri, kayıpları ve bellek sınırını karşılaştır. Yoğun yayın, döngü, dünya değişimi ve yüzlerce abone bağlama/kaldırma sonrasında canlı dinleyici veya nesne referansı sızıntısı kalmasın.
- [ ] **P6.7** [Sürüm başlığını](../Source/ExtendedFoundation/Public/EFFoundationVersion.h) ve [eklenti tanımını](../UnrealExtendedFoundation.uplugin) birlikte güncelle. Yeni API'yi zorunlu kullanan modüllerin en düşük sürümünü açıkça belirt. İsteğe bağlı özellikleri sürüm kontrolüyle koru. Önceki proje örneğini tekrar derle, geçiş kılavuzunu ve test sonuçlarını yayımla.

## 5. Doğrulama ve geri dönüş

**Başlangıç komutları** · Aşağıdakiler mevcut test altyapısını kullanır. Yeni testler P6.1 ile listelere eklendi. Çevrimdışı testler Unreal derlemesini doğrulamaz.

Depo kökünden sürücü testlerini çalıştır.

```sh
python -B -m unittest discover -s Tests/PluginPlans
python -B -m unittest discover -s UnrealExtendedDebug/Scripts
```

Foundation yüklü Development Editor'da mevcut grupları çalıştır.

```text
Automation RunTests ExtendedFoundation.Messages+ExtendedFoundation.GameplayTrace+ExtendedFoundation.Analytics+ExtendedFoundation.Platform
```

[PlanTrial kılavuzundaki](../../Tests/PluginPlans/README.md) motor ve proje yollarını uyarlayarak her sürüm için yeni bir dizin kullan. Oyun denemeleri gerçek bir viewport gerektirir.

```sh
python -B Tests/PluginPlans/validate.py --engine-root "D:/UE_5.9" --trial-dir "D:/Trials/Events59" --playtests --gameplay-trace --asset-trace --capture-inventory
```

**Geçiş sırası** · P0 → P1 → P2 ve P3 → P4 → P5 → P6. Her eklentide önce alıcıyı hazırla, ardından eski ve yeni yayın yolundan yalnız birini etkinleştir. Bir geçiş doğrulanmadan eski yolu silme. Yeni özellikler varsayılan ayarlarla mevcut projelerin yayın, izin ve ağ davranışlarını korumalı.

**Geri dönüş** · Çift teslim, yetki ihlali, kayıp, hassas veri sızıntısı veya bütçe aşımında ilgili geçişi durdur. Yeni aboneliği kaldır, bekleyen işleri geçersiz kıl ve önceki yayıncıyı tek yol olarak etkinleştir. Aynı senaryoyu tekrar çalıştır. Geçmişi yeniden yayımlama, SQL imleçlerini veya oyuncu kayıtlarını değiştirme.

**Tamamlanma ölçütü** · Her eklentinin ortak olayları katalogda izlenebilir, her sonuç için yayın sahibi bellidir ve kalan yerel istisnalar gerekçelidir. Bir proje kendi kanalını eklenti kaynaklarına dokunmadan ekleyebilir. Aynı sandık senaryosu gözlem açıkken ve kapalıyken aynı sonucu verir. Her sürüm için raporlar, örnek izler ve ölçümler ilgili commit ile birlikte saklanır.
